# Blackjack

A desk-sized blackjack gadget: an ESP32 with a 2.8" color screen, four buttons and a knob. The game logic is
plain C++17, written and tested on a PC first, then dropped into the Arduino sketch unchanged.

## Layout

| Folder | What's in it |
|---|---|
| `core/` | the game: cards, shoe, hands, dealer, payouts, the state machine (`Game`), storage interface. No Arduino code. |
| `tests/` | unit tests for everything in `core/` (small `CHECK` harness, no framework) |
| `pc/` | terminal version of the game, with the bankroll saved to `build/bankroll.txt` |
| `esp32/` | the gadget: screen drawing, buttons and knob, bankroll in flash. See [esp32/README.md](esp32/README.md) |

## On the PC

```
make test    # build and run all tests (with AddressSanitizer + UBSan)
make play    # play in the terminal
make clean   # remove build/ (also resets the saved bankroll)
```

CI runs `make test` with `-Werror` on every pull request. Pull requests also need a description that follows
the template.

## How the game works

`Game` is a small state machine. Input arrives as events (`BetUp`, `BetDown`, `Deal`, `Hit`, `Stand`,
`Double`, `Split`), and `isLegal(event)` decides what's allowed in each phase:

```
Betting ──Deal──► PlayerTurn ──(all hands done; dealer plays)──► RoundOver ──Deal──► Betting
                                                                     │
                                                     (bankroll < min bet)
                                                                     ▼
                                                    Broke ──Deal (fresh bankroll)──► Betting
```

The frontends (terminal and ESP32) only translate input into events and draw a read-only `const Game&`.

**Table rules** live in `core/rules.h`: 6 decks, reshuffled at 75%; the dealer stands on all 17s; blackjack
pays 3:2; double on any two cards (also after a split); split once, with one card on split aces. Bets are $2
to $1000 in $2 steps, so every payout is a whole number of dollars. Start with $200.
