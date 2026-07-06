# Capital.com Broker Plugin for Zorro — User Guide

This plugin connects the [Zorro Trading Automaton](https://zorro-project.com) to
[Capital.com](https://capital.com) (CFD broker) through its public REST API.

## Requirements

- Zorro (32-bit) — free or Zorro S
- A Capital.com account (demo or live)
- Windows 7 or newer

## 1. Get an API key from Capital.com

1. Log in to the Capital.com **web platform** (or mobile app).
2. Enable **Two-Factor Authentication (2FA)** — API keys cannot be generated
   without it (Settings → Two-Factor Authentication).
3. Go to **Settings → API integrations → Generate new key**.
4. Give the key a name (e.g. "Zorro"), and set a **custom API password**
   (this is NOT your account password — it is a new password just for the API).
5. Optionally set an expiry date (default: 1 year).
6. Enter your 2FA code. **Copy the API key immediately** — it is shown only once.
7. **Important for demo trading**: switch the platform to *Demo mode* at least
   once (account selector). This creates your demo account. Without it, demo
   login fails with `error.null.accountId`.

You now have three credentials:

| Item | Example | Where it goes |
|---|---|---|
| Identifier (login email) | `you@example.com` | Zorro **User** field |
| API key | `a1B2c3D4e5F6g7H8` | Zorro **Password** field (before the pipe) |
| API password | `MySecret123` | Zorro **Password** field (after the pipe) |

## 2. Install the plugin

Copy `CapitalCom.dll` into the `Plugin` folder of your Zorro installation:

```
Zorro\Plugin\CapitalCom.dll
```

Restart Zorro. "CapitalCom" appears in the broker/account dropdown.

## 3. Configure credentials

**Option A — Zorro login fields:**
- User: `you@example.com`
- Password: `APIKEY|APIPASSWORD` (separated by a pipe `|` character)

**Option B — ini file (recommended):** create `Zorro\Plugin\CapitalCom.ini`:

```ini
[CapitalCom]
Identifier = you@example.com
ApiKey = a1B2c3D4e5F6g7H8
ApiPassword = MySecret123
```

The ini file overrides the login fields. Keep it out of any shared folder or
repository — it contains secrets.

**Demo vs. Live** is selected with Zorro's [Demo] / [Real] toggle.

## 4. Asset names (epics)

Capital.com identifies markets by **epic** codes. Put the epic in the
`Symbol` column of your asset list (`History\AssetsFix.csv` or your own list):

| Usual name | Capital.com epic |
|---|---|
| EUR/USD, GBP/USD, ... | `EURUSD`, `GBPUSD` (slash removed automatically) |
| Gold (XAU/USD) | `GOLD` |
| Silver (XAG/USD) | `SILVER` |
| DAX 40 | `DE40` |
| S&P 500 | `US500` |
| Nasdaq 100 | `US100` |
| Dow Jones 30 | `US30` |
| FTSE 100 | `UK100` |
| Bitcoin | `BTCUSD` |

Search further epics with `GET /api/v1/markets?searchTerm=...` or in the
platform UI. The plugin fetches pip size, minimum lot and pip cost live from
the API at subscription, so those CSV columns self-correct; only the Symbol
mapping is your responsibility.

## 5. What is supported

| Feature | Status | Notes |
|---|---|---|
| Market orders | ✅ | `enterLong/enterShort` |
| Entry limit/stop orders | ✅ | `OrderLimit` → working order (LIMIT/STOP auto-selected) |
| Partial close | ✅ | via netting (opposite market order) |
| Stop loss distance | ✅ | sent with the order (`stopDistance`) |
| Order cancel | ✅ | `exitTrade` on pending order / DO_CANCEL |
| Historical data | ✅ | M1..W1, paged download, ~2017+ for majors (H1) |
| Account info | ✅ | balance, equity, margin |
| Session keep-alive | ✅ | automatic re-login on expiry |
| Real stock SL/TP | ❌ | Capital.com API restriction |
| WebSocket streaming | ❌ | REST polling (sufficient for bar-based strategies) |

## 6. Limits to keep in mind

- **Rate limits**: 10 requests/second; 1 position/order action per 0.1 s
  (the plugin enforces these); demo: max 1000 position openings per hour.
- **Session**: expires after 10 minutes of inactivity; the plugin pings and
  re-logins automatically.
- **Netting account**: one broker position per market (`hedgingMode=false`
  is the default). Long and short on the same market offset each other.
- Weekend spreads are much wider than weekday spreads — don't calibrate
  backtests from weekend quotes.

## 7. Troubleshooting

Log file: `Zorro\Plugin\CapitalCom_log.txt`

| Symptom | Cause / fix |
|---|---|
| `error.null.accountId` on login | No demo account exists — switch the platform to Demo mode once |
| `error.invalid.details` | Wrong email / API key / API password |
| `errorCode: **.exceeded` | Rate limit hit — reduce request frequency |
| Market not found | Wrong epic in the Symbol column |
| History empty | Requested period older than available data |

For diagnostics set `set(DIAGNOSTICS)` or use `brokerCommand(SET_DIAGNOSTICS, 2)`
to log every HTTP request.
