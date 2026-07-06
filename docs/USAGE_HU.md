# Capital.com Broker Plugin Zorróhoz — Használati útmutató

Ez a plugin a [Zorro Trading Automaton](https://zorro-project.com)-t köti össze
a [Capital.com](https://capital.com) CFD brókerrel, annak publikus REST API-ján
keresztül.

## Követelmények

- Zorro (32-bit) — ingyenes vagy Zorro S
- Capital.com számla (demo vagy éles)
- Windows 7 vagy újabb

## 1. API kulcs igénylése a Capital.com-nál

1. Jelentkezz be a Capital.com **webes platformra** (vagy mobil appba).
2. Kapcsold be a **kétfaktoros hitelesítést (2FA)** — enélkül nem
   generálható API kulcs (Settings → Two-Factor Authentication).
3. Menj a **Settings → API integrations → Generate new key** menübe.
4. Adj nevet a kulcsnak (pl. "Zorro"), és adj meg egy **egyedi API jelszót**
   (ez NEM a fiókjelszavad — külön jelszó, csak az API-hoz).
5. Opcionálisan állíts lejáratot (alapértelmezés: 1 év).
6. Írd be a 2FA kódot. **Azonnal másold ki az API kulcsot** — csak egyszer látszik!
7. **Demo kereskedéshez fontos**: válts át a platformon legalább egyszer
   *Demo módra* (számlaválasztó). Ez hozza létre a demo számlát — enélkül a
   demo login `error.null.accountId` hibát ad.

Három adatod lesz:

| Adat | Példa | Hova kerül |
|---|---|---|
| Azonosító (login email) | `te@example.com` | Zorro **User** mező |
| API kulcs | `a1B2c3D4e5F6g7H8` | Zorro **Password** mező (pipe előtt) |
| API jelszó | `TitkosJelszo123` | Zorro **Password** mező (pipe után) |

## 2. Plugin telepítése

Másold a `CapitalCom.dll`-t a Zorro telepítés `Plugin` mappájába:

```
Zorro\Plugin\CapitalCom.dll
```

Indítsd újra a Zorrót. A bróker legördülőben megjelenik a "CapitalCom".

## 3. Hitelesítés beállítása

**A verzió — Zorro login mezők:**
- User: `te@example.com`
- Password: `APIKULCS|APIJELSZO` (pipe `|` karakterrel elválasztva)

**B verzió — ini fájl (ajánlott):** hozz létre `Zorro\Plugin\CapitalCom.ini` fájlt:

```ini
[CapitalCom]
Identifier = te@example.com
ApiKey = a1B2c3D4e5F6g7H8
ApiPassword = TitkosJelszo123
```

Az ini felülírja a login mezőket. Ne tedd megosztott mappába vagy
repositoryba — titkokat tartalmaz!

**Demo vagy éles**: a Zorro [Demo] / [Real] kapcsolójával választható.

## 4. Asset nevek (epic kódok)

A Capital.com **epic** kódokkal azonosítja a piacokat. Az epic az asset lista
`Symbol` oszlopába kerül (`History\AssetsFix.csv` vagy saját lista):

| Megszokott név | Capital.com epic |
|---|---|
| EUR/USD, GBP/USD, ... | `EURUSD`, `GBPUSD` (a perjelet a plugin leveszi) |
| Arany (XAU/USD) | `GOLD` |
| Ezüst (XAG/USD) | `SILVER` |
| DAX 40 | `DE40` |
| S&P 500 | `US500` |
| Nasdaq 100 | `US100` |
| Dow Jones 30 | `US30` |
| FTSE 100 | `UK100` |
| Bitcoin | `BTCUSD` |

További epic-ek: `GET /api/v1/markets?searchTerm=...` vagy a platform UI.
A pip méretet, minimum lot-ot és pip költséget a plugin élőben kéri le az
API-ból feliratkozáskor, ezek a CSV-ben maguktól javulnak; csak a Symbol
mapping a te dolgod.

## 5. Mit tud a plugin

| Funkció | Állapot | Megjegyzés |
|---|---|---|
| Market orderek | ✅ | `enterLong/enterShort` |
| Belépő limit/stop orderek | ✅ | `OrderLimit` → working order (LIMIT/STOP automatikus) |
| Részleges zárás | ✅ | nettósítással (ellentétes market order) |
| Stop loss távolság | ✅ | az orderrel együtt megy (`stopDistance`) |
| Order törlés | ✅ | `exitTrade` függő orderre / DO_CANCEL |
| Historikus adat | ✅ | M1..W1, lapozott letöltés, majorok ~2017-től (H1) |
| Számla info | ✅ | egyenleg, equity, margin |
| Session életben tartás | ✅ | automatikus újra-login lejáratkor |
| Valós részvény SL/TP | ❌ | Capital.com API korlát |
| WebSocket streaming | ❌ | REST polling (bar-alapú stratégiákhoz elég) |

## 6. Korlátok, amikre figyelj

- **Rate limitek**: 10 kérés/másodperc; 1 pozíció/order művelet per 0.1 mp
  (a plugin betartja); demo: max 1000 pozíciónyitás/óra.
- **Session**: 10 perc inaktivitás után lejár; a plugin automatikusan
  pingel és újra-loginol.
- **Netting számla**: piaconként EGY bróker pozíció (`hedgingMode=false`
  az alapértelmezés). Ugyanarra a piacra a long és short kioltja egymást.
- A hétvégi spreadek sokkal szélesebbek a hétköznapinál — backtestet ne
  hétvégi árakból kalibrálj!

## 7. Hibakeresés

Log fájl: `Zorro\Plugin\CapitalCom_log.txt`

| Tünet | Ok / megoldás |
|---|---|
| `error.null.accountId` loginkor | Nincs demo számla — válts a platformon egyszer Demo módra |
| `error.invalid.details` | Rossz email / API kulcs / API jelszó |
| `errorCode: **.exceeded` | Rate limit — csökkentsd a kérések gyakoriságát |
| Market not found | Rossz epic a Symbol oszlopban |
| Üres history | A kért időszak régebbi, mint az elérhető adat |

Diagnosztikához: `set(DIAGNOSTICS)` vagy `brokerCommand(SET_DIAGNOSTICS, 2)` —
minden HTTP kérést logol.
