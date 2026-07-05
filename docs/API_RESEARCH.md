# Capital.com API kutatási jegyzet (2026-07-05)

Forrás: https://open-api.capital.com/ (hivatalos), help.capital.com,
Postman collection: https://github.com/capital-com-sv/capital-api-postman

## Base URL-ek

| Környezet | REST | WebSocket |
|---|---|---|
| **Live** | `https://api-capital.backend-capital.com` | `wss://api-streaming-capital.backend-capital.com/connect` |
| **Demo** | `https://demo-api-capital.backend-capital.com` | ugyanaz |

Minden REST végpont prefix: `/api/v1/`

## Autentikáció

### API kulcs igénylés (felhasználói oldal)
1. 2FA bekapcsolása KÖTELEZŐ
2. Settings → API Integrations → Generate new key
3. Egyedi API jelszó + opcionális lejárat (default 1 év)
4. 2FA kód megadása

### Session létrehozás
```
POST /api/v1/session
Header: X-CAP-API-KEY: <api kulcs>
Body:   {"identifier": "<email>", "password": "<API jelszó>"}
```
(Opcionálisan titkosított jelszó: előbb `GET /session/encryptionKey`.)

**Válasz HEADER-ekben** (nem body!):
- `CST` — authorization token
- `X-SECURITY-TOKEN` — aktív pénzügyi számla azonosító token

Minden további kéréshez ez a 2 header kell.

**Session élettartam: 10 perc inaktivitás** → utána 401 error.
Keep-alive: `GET /api/v1/ping` vagy bármilyen authentikált kérés.

### Session válasz body (fontos mezők)
```json
{
  "accountType": "CFD",
  "currentAccountId": "12345678901234567",
  "currencyIsoCode": "USD",
  "accountInfo": {"balance": 92.89, "deposit": 90.38, "profitLoss": 2.51, "available": 64.66},
  "accounts": [...]
}
```

## Rate limitek

- Általános: **10 kérés/másodperc** / user
- Pozíció/order létrehozás: **1 per 0.1 másodperc**
- `POST /session`: 1/másodperc
- Demo `POST /positions` és `POST /workingorders`: **1000/óra**
- Demo egyenleg max 100 000

## REST végpontok

### Piaci adat
- `GET /api/v1/markets?searchTerm=...` — piacok keresése
- `GET /api/v1/markets/{epic}` — egy piac részletei:
  - `snapshot`: `bid`, `offer`, `marketStatus` (TRADEABLE), `decimalPlacesFactor`, high, low
  - `dealingRules`: `minDealSize.value`, `maxDealSize.value`, `minSizeIncrement.value`
  - `instrument`: `currency`, `lotSize`, `type`
- `GET /api/v1/prices/{epic}?resolution=&max=&from=&to=` — historikus OHLC
  - resolution: `MINUTE, MINUTE_5, MINUTE_15, MINUTE_30, HOUR, HOUR_4, DAY, WEEK`
  - from/to formátum: `YYYY-MM-DDTHH:MM:SS` (UTC)
  - max: adatpontok száma (max 1000)
  - válasz: `prices[]` — `snapshotTimeUTC`, `openPrice{bid,ask}`, `highPrice`, `lowPrice`, `closePrice`, `lastTradedVolume`

### Számla
- `GET /api/v1/accounts` — összes számla:
  `accounts[]: {accountId, accountName, preferred, balance:{balance,deposit,profitLoss,available}}`
- `GET/PUT /api/v1/accounts/preferences` — tőkeáttét + hedging mód
- `POST /api/v1/accounts/topUp` — demo egyenleg feltöltés
- `GET /api/v1/history/activity` — max 1 nap intervallum!
- `GET /api/v1/history/transactions`

### Pozíciók
- `GET /api/v1/positions` — nyitott pozíciók
- `POST /api/v1/positions` — nyitás:
  ```json
  {"epic": "SILVER", "direction": "BUY", "size": 1,
   "guaranteedStop": false, "stopLevel": 20, "profitLevel": 27}
  ```
  Opcionális: `stopDistance`, `stopAmount`, `profitDistance`, `profitAmount`, `trailingStop`
  Válasz: `{"dealReference": "o_98c0de50-..."}`
- `GET /api/v1/positions/{dealId}` — egy pozíció: `position:{dealId, direction, size, level, upl, createdDate}`, `market:{bid, offer}`
- `PUT /api/v1/positions/{dealId}` — SL/TP módosítás
- `DELETE /api/v1/positions/{dealId}` — zárás (TELJES pozíció!)

### Függő orderek
- `GET/POST/PUT/DELETE /api/v1/workingorders` — limit/stop orderek
  POST body: + `level` (ár), `type`: LIMIT vagy STOP, `goodTillDate`

### Megerősítés
- `GET /api/v1/confirms/{dealReference}` — trade végrehajtás:
  ```json
  {"status": "OPEN", "dealStatus": "ACCEPTED", "dealId": "0060...",
   "affectedDeals": [{"dealId": "...", "status": "OPENED"}],
   "level": 24.285, "size": 1, "direction": "BUY"}
  ```

### Egyéb
- `GET /api/v1/time` — szerveridő (auth NÉLKÜL): `{"serverTime": 1649259764171}` (unix ms)
- `GET /api/v1/ping` — session életben tartás
- `DELETE /api/v1/session` — kijelentkezés

## WebSocket API (v2-höz, még nem implementált)

Endpoint: `wss://api-streaming-capital.backend-capital.com/connect`

```json
{
  "destination": "marketData.subscribe",
  "correlationId": "1",
  "cst": "<CST>",
  "securityToken": "<X-SECURITY-TOKEN>",
  "payload": {"epics": ["OIL_CRUDE"]}
}
```
- `marketData.subscribe/unsubscribe` — realtime quote
- `OHLCMarketData.subscribe/unsubscribe` — gyertya stream
- **Max 40 instrumentum** / kapcsolat
- `ping` üzenet 10 percenként kötelező

## Fontos korlátok

- SL/TP **nem elérhető valós részvényekre**
- Session 10 perc inaktivitás után lejár
- Demo számla: 100k max egyenleg
- History activity lekérés: max 1 nap tartomány
