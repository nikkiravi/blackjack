// esp32/esp32.ino: blackjack gadget — ESP32 + 2.8" TFT, four buttons and a rotary encoder; game logic in core/

#include <string>
#include <TFT_eSPI.h>
#include "game.h"
#include "rng.h"
#include "payout.h"
#include "preferences_storage.h"

SeededRandomGenerator rng(esp_random());   // declared before game, which holds a reference to it
Game game(rng);
TFT_eSPI tft;

PreferencesStorage storage;   // bankroll persisted in flash
int last_saved = 0;           // last value written, so we only write on change

// card geometry (px)
const int CARD_W = 40;
const int CARD_H = 56;
const int CARD_RADIUS = 4;
const int CARD_PAD = 4;       // card edge to rank text
const int CARD_GAP = 10;      // between cards in a hand
const int CARD_INSET = 3;     // card back edge to its border
const int ROW_W = 300; // full-width row: 20px margin each side

// deck (top-right) stacked card backs, thinner as the shoe runs down
const int DECK_X      = 270;
const int DECK_Y      = 20;
const int DECK_LAYERS = 5;    // full shoe
const int DECK_OFFSET = 2;    // px between layers
const int DEALER_W    = DECK_X - 20 - CARD_GAP;   // dealer row stops before the deck

// timing constants (ms)
const unsigned long REVEAL_PAUSE_MS = 2000;   // final table shown before the result banner
const unsigned long DEAL_STEP_MS = 1000;  // pause between each card dealt

// player hand layout (px)
const int HAND_X0      = 20;    // first hand
const int HAND_SPACING = 150;   // between split hands
const int CARDS_Y      = 124;   // cards row

// debounced push button; INPUT_PULLUP, so LOW = pressed
struct Button {
  int pin;
  int stableState = HIGH;           // debounced state
  int lastRaw = HIGH;               // last raw read
  unsigned long lastChangeMs = 0;   // when lastRaw last changed
};

Button hitButton{26};      // green
Button standButton{25};    // red
Button doubleButton{33};   // yellow
Button splitButton{32};    // blue
Button knobButton{13};     // encoder press → Deal

// KY-040 encoder
const int KNOB_CLK = 27;
const int KNOB_DT  = 14;

const unsigned long DEBOUNCE_MS = 20;

// true once per debounced state change
bool updateButton(Button& button){
  int raw = digitalRead(button.pin);
  unsigned long now = millis();

  if(raw != button.lastRaw) {        // still moving: restart the settle timer
    button.lastRaw = raw;
    button.lastChangeMs = now;
    return false;
  }

  if(now - button.lastChangeMs >= DEBOUNCE_MS && raw != button.stableState) {
    button.stableState = raw;
    return true;
  }

  return false;
}

int lastClk = HIGH;

// true once per detent: on CLK's falling edge, DT HIGH = clockwise (BetUp), LOW = counter-clockwise (BetDown)
bool knobTurned(Event& out) {
  int clk = digitalRead(KNOB_CLK);
  bool turned = false;
  if(lastClk == HIGH && clk == LOW) {
    out = (digitalRead(KNOB_DT) == HIGH) ? Event::BetUp : Event::BetDown;
    turned = true;
  }
  lastClk = clk;
  return turned;
}


static std::string rankText(Rank rank){
  switch(rank){
    case Rank::Ace: return "A";
    case Rank::Two: return "2";
    case Rank::Three: return "3";
    case Rank::Four: return "4";
    case Rank::Five: return "5";
    case Rank::Six: return "6";
    case Rank::Seven: return "7";
    case Rank::Eight: return "8";
    case Rank::Nine: return "9";
    case Rank::Ten: return "10";
    case Rank::Jack: return "J";
    case Rank::Queen: return "Q";
    case Rank::King: return "K";
  }
  return "?";
}

// heart centered on (cx, cy), ~w px: two circle bumps + a downward triangle
void drawHeart(int cx, int cy, int w, uint16_t color) {
  int r = w / 4;
  tft.fillCircle(cx - r, cy - r, r, color);     // left bump
  tft.fillCircle(cx + r, cy - r, r, color);     // right bump
  tft.fillTriangle(cx - 2 * r, cy - r,          // top-left corner
                   cx + 2 * r, cy - r,          // top-right corner
                   cx,         cy + 2 * r,          // bottom point
                   color);
}

// diamond centered on (cx, cy): two triangles sharing the side points; taller than wide
void drawDiamond(int cx, int cy, int w, uint16_t color) {
  int h  = w / 2;   // half height
  int hw = w / 3;   // half width
  tft.fillTriangle(cx,      cy - h,       // top point
                   cx - hw, cy,           // left side point
                   cx + hw, cy,           // right side point
                   color);
  tft.fillTriangle(cx - hw, cy,           // left side point
                   cx + hw, cy,           // right side point
                   cx,      cy + h,       // bottom point
                   color);
}

// spade centered on (cx, cy): upward triangle on two bumps, plus a stem
void drawSpade(int cx, int cy, int w, uint16_t color) {
  int r = w / 4;
  tft.fillCircle(cx - r, cy, r, color);         // left bump
  tft.fillCircle(cx + r, cy, r, color);         // right bump
  tft.fillTriangle(cx,         cy - 3 * r,      // top point
                   cx - 2 * r, cy,              // base left
                   cx + 2 * r, cy,              // base right
                   color);
  tft.fillTriangle(cx,         cy,              // stem top (hidden between the bumps)
                   cx - r,     cy + 2 * r,      // stem bottom-left
                   cx + r,     cy + 2 * r,      // stem bottom-right
                   color);
}

// club centered on (cx, cy): three overlapping leaves plus the spade's stem
void drawClub(int cx, int cy, int w, uint16_t color) {
  int r = w / 4;
  tft.fillCircle(cx,     cy - r - r / 2, r, color);   // top leaf: 1.5r up so all three overlap
  tft.fillCircle(cx - r, cy,             r, color);   // left leaf
  tft.fillCircle(cx + r, cy,             r, color);   // right leaf
  tft.fillTriangle(cx,     cy,                  // stem top
                   cx - r,     cy + 2 * r,      // stem bottom-left
                   cx + r,     cy + 2 * r,      // stem bottom-right
                   color);
}

// one place that maps a suit to its shape
void drawSuit(int cx, int cy, int w, Suit suit, uint16_t color) {
  switch(suit) {
    case Suit::Hearts:   drawHeart(cx, cy, w, color); break;
    case Suit::Diamonds: drawDiamond(cx, cy, w, color); break;
    case Suit::Clubs:    drawClub(cx, cy, w, color); break;
    case Suit::Spades:   drawSpade(cx, cy, w, color); break;
  }
}

// face-up card at (x, y) = top-left: rank, small corner suit, big center suit
void drawCard(int x, int y, const Card& card) {
  tft.fillRoundRect(x, y, CARD_W, CARD_H, CARD_RADIUS, TFT_WHITE);

  bool isRed = (card.suit == Suit::Hearts || card.suit == Suit::Diamonds);
  uint16_t ink = isRed ? TFT_RED : TFT_BLACK;

  tft.setTextColor(ink, TFT_WHITE);
  tft.setTextSize(2);
  tft.setCursor(x + CARD_PAD, y + CARD_PAD);
  tft.print(rankText(card.rank).c_str());
  tft.drawRoundRect(x, y, CARD_W, CARD_H, CARD_RADIUS, TFT_DARKGREY);   // edge visible when cards overlap

  drawSuit(x + 9,  y + 29, 10, card.suit, ink);   // corner
  drawSuit(x + 25, y + 43, 18, card.suit, ink);   // center
}

// card spacing: normal gap, squeezed so `count` cards fit in maxWidth
int cardStep(size_t count, int maxWidth) {
  int step = CARD_W + CARD_GAP;
  if(count < 2) {
    return step;
  }

  int fit = (maxWidth - CARD_W) / static_cast<int>(count - 1);
  return (fit < step) ? fit : step;
}

// cards left to right from (x, y), overlapping if needed to stay within maxWidth
void drawHand(int x, int y, const Hand& hand, int maxWidth) {
  for(size_t idx = 0; idx < hand.cards.size(); idx++) {
    int cardX = x + static_cast<int>(idx) * cardStep(hand.cards.size(), maxWidth);
    drawCard(cardX, y, hand.cards[idx]);
  }
}

// face-down card (dealer's hole card)
void drawCardBack(int x, int y) {
  tft.fillRoundRect(x, y, CARD_W, CARD_H, CARD_RADIUS, TFT_NAVY);
  tft.drawRoundRect(x + CARD_INSET, y + CARD_INSET,
                    CARD_W - 2 * CARD_INSET, CARD_H - 2 * CARD_INSET,
                    CARD_RADIUS, TFT_WHITE);
}

// shoe as stacked card backs: 1..DECK_LAYERS layers by cards remaining; back layer drawn first
void drawDeck(const Shoe& shoe) {
  int total = static_cast<int>(shoe.cards.size());
  int remaining = static_cast<int>(shoe.remainingCards());
  int layers = 1 + (remaining * (DECK_LAYERS - 1)) / total;   // multiply first: integer division

  for(int idx = layers - 1; idx >= 0; idx--) {
    drawCardBack(DECK_X + idx * DECK_OFFSET, DECK_Y + idx * DECK_OFFSET);
  }
}

// per-hand result box over that hand's cards (split rounds only, so no blackjack)
void drawHandResult(int x, int y, const PlayerHand& player_hand, const Game& game) {
  Outcome outcome = handOutcome(player_hand.hand, game.dealer, true);
  int net = payout(outcome, player_hand.bet, game.rules) - player_hand.bet;   

  const char* word = "PUSH";
  uint16_t color = TFT_WHITE;

  if(player_hand.hand.isBust()) {
    word = "BUST"; color = TFT_RED;
  } else if(outcome == Outcome::Win) {
    word = "WIN"; color = TFT_GREEN;
  } else if(outcome == Outcome::Lose) {
    word = "LOSE"; color = TFT_RED;
  }

  char money[12];
  snprintf(money, sizeof(money), "%s$%d", net > 0 ? "+" : (net < 0 ? "-" : ""), abs(net));

  tft.fillRoundRect(x, y, 140, CARD_H, 8, TFT_BLACK);
  tft.drawRoundRect(x, y, 140, CARD_H, 8, color);   // border matches the result
  tft.setTextColor(color, TFT_BLACK);
  tft.setTextSize(2);
  tft.setTextDatum(MC_DATUM);          // drawString x,y = text center
  tft.drawString(word,  x + 70, y + 18);
  tft.drawString(money, x + 70, y + 40);
  tft.setTextDatum(TL_DATUM);          // restore default for drawTable
}

// centered result banner for a single hand; split rounds get per-hand boxes instead
void drawResultBanner(const Game& game) {
  bool isSplit = game.player_hands.size() > 1;

  if(isSplit) {
    for(size_t idx = 0; idx < game.player_hands.size(); idx++) {
      int handX = HAND_X0 + static_cast<int>(idx) * HAND_SPACING;
      drawHandResult(handX, CARDS_Y, game.player_hands[idx], game);
    }
    return;
  }

  bool anyBlackjack = false;
  int totalBet = 0;
  int totalBack = 0;
  for(const PlayerHand& player_hand : game.player_hands) {
    Outcome outcome = handOutcome(player_hand.hand, game.dealer, isSplit);
    if(outcome == Outcome::Blackjack) {
      anyBlackjack = true;
    }
    totalBet  += player_hand.bet;
    totalBack += payout(outcome, player_hand.bet, game.rules);   // includes the stake
  }

  const char* text  = "PUSH";
  uint16_t    color = TFT_WHITE;
  if(anyBlackjack) {
    text  = "BLACKJACK!";
    color = TFT_YELLOW;
  } else if(totalBack > totalBet) {
    text  = "YOU WIN!";
    color = TFT_YELLOW;
  } else if(totalBack < totalBet) {
    text  = "YOU LOSE";
    color = TFT_RED;
  }

  tft.fillRoundRect(30, 80, 260, 80, 10, TFT_BLACK);
  tft.drawRoundRect(30, 80, 260, 80, 10, color);

  tft.setTextSize(4);
  tft.setTextColor(color, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);          // center on (x, y)
  tft.drawString(text, 160, 120);
  tft.setTextDatum(TL_DATUM);          // restore defaults for drawTable
  tft.setTextSize(2);
}

// replays the dealer's finished hand: hole card flips, then one card per DEAL_STEP_MS with a running total
void revealDealer(const Hand& dealer) {
  Hand shown;
  shown.addCard(dealer.cards[0]);

  for(size_t idx = 1; idx < dealer.cards.size(); idx++) {
    shown.addCard(dealer.cards[idx]);

    int cardX = 20 + static_cast<int>(idx) * cardStep(dealer.cards.size(), DEALER_W);
    drawCard(cardX, 20, dealer.cards[idx]);   // dealer row

    tft.fillRect(20, 0, 200, 16, TFT_DARKGREEN);
    tft.setCursor(20, 0);
    tft.printf("DEALER  %d", shown.total());
    delay(DEAL_STEP_MS);
  }
}

// full redraw for the current phase (read-only view of the game)
void drawTable(const Game& game) {
  tft.fillScreen(TFT_DARKGREEN);
  tft.setTextColor(TFT_WHITE, TFT_DARKGREEN);
  tft.setTextSize(2);

  // stack of cards in the top-right corner, thinner as the shoe runs down
  drawDeck(game.shoe);

  // first RoundOver draw only: core already finished the dealer, so the screen replays it
  static Phase lastDrawnPhase = Phase::Betting;
  bool revealing = (game.current_phase == Phase::RoundOver && lastDrawnPhase != Phase::RoundOver);

  // dealer: hole card hidden during PlayerTurn; nothing while betting
  if(game.current_phase == Phase::PlayerTurn || revealing) {
    tft.setCursor(20, 0);
    tft.printf("DEALER");
    drawCard(20, 20, game.dealer.cards[0]);
    drawCardBack(20 + CARD_W + CARD_GAP, 20);
  } else if(game.current_phase != Phase::Betting) {
    tft.setCursor(20, 0);
    tft.printf("DEALER  %d", game.dealer.total());
    drawHand(20, 20, game.dealer, DEALER_W);
  }

  // player hands, side by side after a split (labels kept short to fit 150 px)
  const int totalY = 86;
  const int betY   = 104;

  if(game.current_phase != Phase::Betting) {
    for(size_t idx = 0; idx < game.player_hands.size(); idx++) {
      const PlayerHand& player_hand = game.player_hands[idx];
      int handX = HAND_X0 + static_cast<int>(idx) * HAND_SPACING;

      tft.setCursor(handX, totalY);
      tft.printf("TOTAL %d", player_hand.hand.total());

      tft.setCursor(handX, betY);
      tft.printf("BET $%d", player_hand.bet);

      int handW = (game.player_hands.size() > 1) ? HAND_SPACING - CARD_GAP : ROW_W;   // full width if no split
      drawHand(handX, CARDS_Y, player_hand.hand, handW);

      if(game.current_phase == Phase::PlayerTurn && idx == game.split_idx) {
        tft.fillRect(handX, CARDS_Y + CARD_H + 4, 140, 3, TFT_YELLOW);   // active hand
      }
    }
  }

  tft.setCursor(20, 200);
  tft.printf("$%d   bet $%d", game.bankroll, game.bet);

  // status line (max 24 chars at size 2)
  tft.setCursor(20, 220);
  switch(game.current_phase) {
    case Phase::Betting:    tft.print("Feeling lucky?");           break;
    case Phase::PlayerTurn: tft.print("Your move, high roller");   break;
    case Phase::RoundOver:  tft.print("One more round?");          break;
    case Phase::Broke:      tft.print("Bankrupt! Press to retry"); break;
  }

  // banner drawn last (on top)
  if(game.current_phase == Phase::RoundOver) {
    if(revealing) {
      revealDealer(game.dealer);
      delay(REVEAL_PAUSE_MS);
    }
    drawResultBanner(game);
  }
  lastDrawnPhase = game.current_phase;
}

const unsigned long WARNING_MS = 1000;   // red status-line warning stays up this long

// why an event was rejected; only called when !isLegal
const char* warningText(const Game& game, Event event) {
  if(game.current_phase == Phase::RoundOver || game.current_phase == Phase::Broke) {
    return "Press knob to continue";
  }

  bool betting = (game.current_phase == Phase::Betting);   
  switch(event) {
    case Event::BetUp:   return betting ? "Can't bet more"   : "Bets locked mid-hand";   
    case Event::BetDown: return betting ? "Min bet reached"  : "Bets locked mid-hand";
    case Event::Deal:    return betting ? "Not enough money" : "Already dealt";
    case Event::Hit:     return "Deal first";   
    case Event::Stand:   return "Deal first";
    case Event::Double:  return betting ? "Deal first" : "Can't double now";
    case Event::Split:   return betting ? "Deal first" : "Can't split now";
  }
  return "Not now";   
}

// red status bar for WARNING_MS, then full redraw (blocks input meanwhile)
void showWarning(const char* msg) {
  tft.fillRect(0, 220, 320, 20, TFT_RED);
  tft.setTextColor(TFT_WHITE, TFT_RED);
  tft.setTextSize(2);
  tft.setCursor(20, 220);
  tft.print(msg);
  delay(WARNING_MS);
  drawTable(game);   // restore the table after the warning
}

// single entry point for input: play legal events, explain illegal ones
void send(Event event) {
  if(game.isLegal(event)) {
    game.handleEvent(event);
    drawTable(game);
  } else {
    showWarning(warningText(game, event));
  }
}

// Serial debug input: + - n h s d p ('n' = Deal; the monitor sends newlines, so Enter can't be used)
bool keyToEvent(char key, Event& out) {
  switch(key) {
    case '+': out = Event::BetUp;   return true;
    case '-': out = Event::BetDown; return true;
    case 'n': out = Event::Deal;    return true;
    case 'h': out = Event::Hit;     return true;
    case 's': out = Event::Stand;   return true;
    case 'd': out = Event::Double;  return true;
    case 'p': out = Event::Split;   return true;
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  pinMode(hitButton.pin, INPUT_PULLUP);
  pinMode(standButton.pin, INPUT_PULLUP);
  pinMode(doubleButton.pin, INPUT_PULLUP);
  pinMode(splitButton.pin, INPUT_PULLUP);
  pinMode(KNOB_CLK, INPUT_PULLUP);
  pinMode(KNOB_DT,  INPUT_PULLUP);
  pinMode(knobButton.pin,  INPUT_PULLUP);   // KY-040 has no pull-up on SW
  Serial.println("Blackjack gadget started: press a button");
  tft.init();                      // also turns on the backlight (TFT_BL)
  tft.setRotation(3);              // landscape 320x240, flipped to match how the screen is mounted

  // restore bankroll before the first draw; too little to bet → Broke screen
  game.bankroll = storage.loadBankroll(game.rules.startingBankroll);
  if(game.bankroll < game.rules.minBet) {
    game.current_phase = Phase::Broke;
  }
  last_saved = game.bankroll;
  drawTable(game);
}

// input → Event → send; persist bankroll on change
void loop() {
  Event turn;
  if(knobTurned(turn)) {
    send(turn);
  }

  // press edge only (held = one event). updateButton goes first so && never skips it
  if(updateButton(knobButton) && knobButton.stableState == LOW) {
    send(Event::Deal);
  }
  if(updateButton(hitButton) && hitButton.stableState == LOW) {
    send(Event::Hit);
  }
  if(updateButton(standButton) && standButton.stableState == LOW) {
    send(Event::Stand);
  }
  if(updateButton(doubleButton) && doubleButton.stableState == LOW) {
    send(Event::Double);
  }
  if(updateButton(splitButton) && splitButton.stableState == LOW) {
    send(Event::Split);
  }

  if(Serial.available() > 0) {
    char key = static_cast<char>(Serial.read());
    if(key == '\r' || key == '\n') {
      return;
    }

    Event event;
    if(keyToEvent(key, event)) {
      send(event);
    }
  }

  // write-on-change: a few flash writes per round, not per loop
  if(game.bankroll != last_saved) {
    storage.saveBankroll(game.bankroll);
    last_saved = game.bankroll;
  }
}
