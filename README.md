# Zorro Capital.com Broker Plugin

Zorro broker plugin DLL a **Capital.com** brókerhez (CFD kereskedés REST API-n keresztül).

## Verzió: 1.0.0 (kezdeti, REST-alapú)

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
| BrokerBuy2 | ✅ | POST /positions (market), stopLevel dStopDist-ből |
| BrokerSell2 | ✅ | DELETE /positions/{dealId} (teljes zárás) |
| BrokerTrade | ✅ | GET /positions/{dealId} |
| BrokerAccount | ✅ | GET /accounts |
| BrokerHistory2 | ✅ | GET /prices/{epic}, max 1000 bar/kérés |
| BrokerCommand | ✅ | alap parancsok (SET_SYMBOL, SET_AMOUNT, GET_POSITION...) |

## Korlátok (v1.0)

- **Limit order**: még nincs (workingorders endpoint később) — dLimit esetén market order + log warning
- **Részleges zárás**: nincs — DELETE mindig a teljes pozíciót zárja
- **WebSocket streaming**: nincs — REST polling (10 req/s limit bőven elég)
- **Rate limitek**: 10 req/s általános; pozíció/order: 1 per 0.1s (a plugin betartja);
  demo POST /positions: 1000/óra
- SL/TP valós részvényeknél nem elérhető (Capital.com korlát)

## Build

Visual Studio 2019+ (v142 toolset), **Win32/x86** Release:
```powershell
msbuild CapitalCom.sln /p:Configuration=Release /p:Platform=Win32
```

## API dokumentáció

Részletes kutatási jegyzet: [docs/API_RESEARCH.md](docs/API_RESEARCH.md)
Hivatalos docs: https://open-api.capital.com/
