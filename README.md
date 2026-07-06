# Zorro Capital.com Broker Plugin

Zorro broker plugin DLL a **Capital.com** brókerhez (CFD kereskedés REST API-n keresztül).

📖 **User guide / Használati útmutató**: [English](docs/USAGE_EN.md) | [Magyar](docs/USAGE_HU.md)

⬇️ **Kész DLL / Prebuilt DLL**: [bin/CapitalCom.dll](bin/CapitalCom.dll) — másold a `Zorro\Plugin\` mappába / copy into `Zorro\Plugin\`

## Verzió: 1.1.0

- v1.1.0: limit/stop orderek (workingorders) + részleges zárás (netting) + DO_CANCEL
- v1.0.1: history fix — from+to+max együtt 400-at ad, csak to+max lapozás
- v1.0.0: kezdeti REST-alapú verzió

## API feltételek (Capital.com oldal alapján, 2026-07)

1. **Capital.com számla** (demo vagy éles)
2. **Kétfaktoros hitelesítés (2FA) KÖTELEZŐ** az API kulcs generálásához
3. **API kulcs generálás**: Settings → API Integrations → Generate new key
   - Egyedi API jelszót kell megadni (ez NEM a fiók jelszava!)
   - Lejárat: alapértelmezett 1 év
   - Jelenleg csak trading (teljes jogú) kulcs létezik, read-only nincs
4. Session: 10 perc inaktivitás után lejár → a plugin automatikusan újra-loginol

## Zorro beállítás

### Accounts.csv / Login mezők
- **User**: Capital.com email cím (identifier)
- **Password**: `APIKULCS|APIJELSZO` (pipe `|` karakterrel elválasztva)
- Demo/Real váltás: Zorro [Demo]/[Real] kapcsoló

Alternatíva: `Zorro\Plugin\CapitalCom.ini`:
```ini
Identifier = email@example.com
ApiKey = xXxXxXxXxXxX
ApiPassword = titkosjelszo
```
(Az ini felülírja a Login mezőket, ha létezik.)

### Telepítés
`Release\CapitalCom.dll` → `Zorro\Plugin\` mappába másolni (32-bit Zorro).

```powershell
Copy-Item -Force Release\CapitalCom.dll "C:\Users\Administrator\Desktop\z3\Plugin\"
```

## Asset nevek (epic)

A Zorro asset névből a `/` eltávolításra kerül: `EUR/USD` → `EURUSD`.
Capital.com epic példák: `EURUSD`, `GOLD`, `SILVER`, `US500`, `OIL_CRUDE`, `BTCUSD`.
Az AssetList-be közvetlenül az epic-et érdemes írni.

## Implementált Zorro API

| Függvény | Állapot | Megjegyzés |
|---|---|---|
| BrokerOpen / Login / Logout | ✅ | POST /session, CST + X-SECURITY-TOKEN tokenek |
| BrokerTime | ✅ | GET /time + keep-alive ping 4 percenként |
| BrokerAsset | ✅ | GET /markets/{epic} — bid/offer polling |
| BrokerBuy2 | ✅ | market: POST /positions; limit: POST /workingorders (LIMIT/STOP auto) |
| BrokerSell2 | ✅ | teljes: DELETE /positions; részleges: ellentétes POST (netting) |
| BrokerTrade | ✅ | GET /positions/{dealId}; pending order fill/cancel detektálás |
| BrokerAccount | ✅ | GET /accounts |
| BrokerHistory2 | ✅ | GET /prices/{epic}, to+max lapozás, max 1000 bar/kérés |
| BrokerCommand | ✅ | SET_SYMBOL, SET_AMOUNT, GET_POSITION, DO_CANCEL... |

## Működési részletek (v1.1)

- **Limit order**: dLimit alapján automatikus LIMIT (jobb ár) vagy STOP (rosszabb ár)
  working order. Fill detektálás: BrokerTrade polling; törlés: DO_CANCEL vagy exitTrade.
- **Részleges zárás**: a Capital.com DELETE mindig a TELJES pozíciót zárja (a size body-t
  figyelmen kívül hagyja — demo-n tesztelve!), ezért részleges zárás = ellentétes irányú
  market order. `hedgingMode=false` (netting, alapértelmezés) esetén ez nettósít.
  FONTOS: a maradék pozíció ÚJ dealId-t kap — a plugin automatikusan újramappeli.
- **Netting számla**: egy epic-hez EGY broker pozíció tartozik. Ha több Zorro trade fut
  ugyanarra az assetre, közös dealId-n osztoznak; a plugin trade-enként könyveli a méretet.
  Figyelem: hedging (long+short egyszerre ugyanarra) nettósítódik!

## Korlátok

- **WebSocket streaming**: nincs — REST polling (10 req/s limit bőven elég)
- **Rate limitek**: 10 req/s általános; pozíció/order: 1 per 0.1s (a plugin betartja);
  demo POST /positions: 1000/óra
- SL/TP valós részvényeknél nem elérhető (Capital.com korlát)
- SL/TP utólagos módosítás (PUT /positions) még nincs bekötve

## Új felhasználó beüzemelése (egyszeri, kézzel)

1. Capital.com számla + **2FA bekapcsolás** (enélkül nincs API kulcs)
2. Settings → API integrations → Generate new key (egyedi API jelszóval)
3. **Demo módra váltás egyszer a platformon** — enélkül a demo API
   `error.null.accountId` hibát ad, mert nem létezik demo számla!
4. `Zorro\Plugin\CapitalCom.ini` kitöltése (Identifier/ApiKey/ApiPassword)
5. Asset lista Capital.com epic nevekkel (minta: History\AssetsCapitalCom.csv)

## Build

Visual Studio 2019+ (v142 toolset), **Win32/x86** Release:
```powershell
msbuild CapitalCom.sln /p:Configuration=Release /p:Platform=Win32
```

## API dokumentáció

Részletes kutatási jegyzet: [docs/API_RESEARCH.md](docs/API_RESEARCH.md)
Hivatalos docs: https://open-api.capital.com/
