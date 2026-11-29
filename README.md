# OrbisPlaytime

**1.5 — можно пользоваться.** Счёт времени стабилен, статистика переживает
закрытие игры, крэш и сон. Перед обновлением с 0.5 и старше удалите старый
`playtime_tracker.prx` со строкой из `[default]` в `/data/GoldHEN/plugins.ini`:
те версии могли ронять приложения из-за невыровненного стека.

Известное ограничение: у части игр вместо названия показывается Title ID
(`CUSA00557`). Лечится файлом `names.ini` — см. раздел «Названия игр».

Минимальный резидентный трекер игрового времени для PS4 (GoldHEN), плюс
крошечное homebrew-приложение для просмотра статистики.

- Плагин: `playtime_tracker.prx` — загружается GoldHEN в процесс игры, не
  содержит polling-циклов, не трогает рендер и сеть.
- Просмотрщик: `OrbisPlaytime.pkg` — статичный экран со списком игр, общим
  временем, числом сессий и датой последнего запуска. Умеет экспортировать JSON.
- Данные: `/data/GoldHEN/playtime/`.

> Это homebrew для консолей с GoldHEN. PKG — fake/unsigned, не для OFW.
> Проект не содержит кода Sony и не связан с Sony Interactive Entertainment.

## Почему отдельное приложение (вариант «а»)

| Вариант | Плюсы | Минусы |
|---|---|---|
| **A. Отдельное homebrew-приложение** (выбран) | Плагин остаётся крошечным; нет хуков рендера; невозможно уронить FPS; простота и предсказуемость | Нужно закрыть игру, чтобы открыть статистику; ещё один PKG |
| B. Оверлей поверх игры | Статистика видна в игре | Хук кадра/рендера, риск падения и влияния на FPS, больше кода и прав |
| C. Локальный HTTP/JSON-сервер | Смотреть с ПК/телефона | Сетевой стек, демон, безопасность, лишний расход ресурсов |
| D. Только уведомление при выходе | Ноль UI-кода | Нельзя посмотреть список и историю |

Выбран A: он лучше всего соответствует требованию «0% CPU в игре и никакого
влияния на игру». Плагин только считает время и пишет крошечный журнал;
рендеринг статистики вынесен в отдельный процесс, который запускается
пользователем.

## Как это работает

```
GoldHEN plugin_loader
        |
        |  plugins.ini [default]
        v
playtime_tracker.prx  (в процессе игры)
        |
        |  plugin_load: title id + TITLE из param.sfo
        |  session.bin: старт сессии, чекпоинт раз в N минут
        |  atexit / plugin_unload: финализация
        v
/data/GoldHEN/playtime/playtime.bin   (atomic tmp + rename)
        ^
        |  читает
OrbisPlaytime.pkg (viewer, отдельный процесс)
```

### Событийная модель

1. `plugin_load` вызывается один раз при входе в приложение.
2. Плагин берёт Title ID через `sys_sdk_proc_info()` (GoldHEN SDK) и,
   если возможно, название из `param.sfo`.
3. Стартует сессия. В журнал сразу пишется 128-байтная запись.
4. Во время игры **нет** опроса состояния, хуков кадров и дисковых операций.
   Единственный фоновый поток спит `checkpoint_minutes` (по умолчанию 10) и
   обновляет только журнал. Это страховка от краша/выдёргивания питания.
5. При выходе (`atexit`, `plugin_unload`, `module_stop`) сессия добавляется к
   агрегату и атомарно сохраняется. Журнал удаляется.
6. Если процесс убили, при следующем запуске плагин находит «осиротевший»
   журнал, один раз добавляет его время (id записи защищает от двойного
   слияния) и начинает новую сессию.

### Режим покоя

Время считается по `CLOCK_MONOTONIC`, который на Orbis/FreeBSD не идёт, пока
консоль в rest mode. Поэтому сон не попадает в игровое время, даже если
интервал был закрыт уже после пробуждения. `CLOCK_BOOTTIME` снимается для
диагностики, но в сумму не добавляется. Это позволяет не будить игру и не
ставить хуки на suspend/resume.

### Сбои

| Событие | Что происходит |
|---|---|
| Обычный выход из игры | `atexit`/`plugin_unload` финализирует точно |
| Краш игры / выдёрнули питание | теряется максимум последний интервал чекпоинта (10–15 мин) |
| Краш между записью stats и удалением журнала | `last_merged_id` не даёт учесть сессию дважды |
| Повреждён `playtime.bin` | файл переименовывается в `playtime.bin.bad`, история не затирается молча |
| Файл новее формата | плагин не перезаписывает его (защита от downgrade) |
| Нет прав на `/data` | плагин тихо работает без записи; игра не падает |

## Установка

Готовые файлы: [OrbisPlaytime.pkg](https://github.com/cristalix1212-dot/ps4-playtime/releases/latest/download/OrbisPlaytime.pkg)
и [playtime_tracker.prx](https://github.com/cristalix1212-dot/ps4-playtime/releases/latest/download/playtime_tracker.prx).

Нужен GoldHEN 2.3+ с включённой загрузкой плагинов.

1. Установите `OrbisPlaytime.pkg` (GoldHEN → Debug Settings → Package Installer,
   либо положите в `/data/pkg/` и установите).
2. Запустите **OrbisPlaytime**.
3. Нажмите **SQUARE** — приложение скопирует встроенный
   `assets/playtime_tracker.prx` в `/data/GoldHEN/plugins/` и добавит строку в
   `[default]` файла `/data/GoldHEN/plugins.ini`.
4. Запустите игру, поиграйте, выйдите.
5. Снова откройте **OrbisPlaytime**.

Если автоматическая установка недоступна (например, sandbox не даёт писать в
`/data/GoldHEN`), скопируйте PRX по FTP и добавьте вручную:

```ini
[default]
/data/GoldHEN/plugins/playtime_tracker.prx
```

PRX также лежит отдельно в релизе: `playtime_tracker.prx`.

### Управление

| Кнопка | Действие |
|---|---|
| UP / DOWN | прокрутка списка |
| TRIANGLE | экспорт `/data/GoldHEN/playtime/playtime.json` |
| SQUARE | установить/обновить плагин и прописать его в `plugins.ini` |
| OPTIONS | перечитать статистику |
| PS button | закрыть приложение (штатное меню PS4) |

## Конфигурация

`/data/GoldHEN/playtime/config.ini` (необязательно):

```ini
; минуты между страховочными чекпоинтами; 1..60, по умолчанию 1
checkpoint_minutes=1

; сессии короче этого порога не попадают в статистику; 0..600, по умолчанию 30
min_session_seconds=30
```

Файл читается один раз при загрузке плагина. Изменения — со следующего запуска
игры. Каталог `/data/GoldHEN/playtime/` создаётся автоматически.

Если у игры нет нормального `TITLE` в `param.sfo`, можно задать имя вручную в
`/data/GoldHEN/playtime/names.ini`:

```ini
CUSA00557=The Last of Us Remastered
CUSA12345=My Unsigned Build
```

## Данные

```
/data/GoldHEN/playtime/
├── playtime.bin      # агрегат, 32 + N*104 байт, CRC32
├── session.bin       # журнал текущей/осиротевшей сессии, 128 байт, CRC32
├── playtime.json     # появляется после TRIANGLE
├── config.ini        # необязательный
└── playtime.bin.bad  # только если основной файл был повреждён
```

Формат v1 (little-endian, packed):

| Структура | Поле | Размер |
|---|---|---|
| header | magic `PTS1`, version, header_size, record_size, count, flags, last_merged_id, crc | 32 |
| record | title_id[16], name[64], total_seconds u64, sessions u32, reserved u32, last_played u64 | 104 |
| journal | magic `PTSJ`, version, flags, id u64, title_id[16], name[64], start_wall, last_wall, active_seconds, crc | 128 |

- Максимум 256 игр. При переполнении вытесняется запись с самым старым
  `last_played`.
- Запись атомарная: временный файл в том же каталоге → `fsync` → `rename`.
- v0 (без имени) читается и мигрирует в v1; файлы более новой версии не
  перезаписываются.
- JSON — только для чтения человеком/скриптами; источник истины — `playtime.bin`.

## Ресурсы

| Параметр | Значение |
|---|---|
| PRX | ~54 КБ (53.1 KiB); жёсткий предел 100 КБ соблюдён |
| Статическая RAM плагина | ~47 КБ BSS + стек потока (по умолчанию ОС) |
| Потоки | 1 detached, спит 600 с |
| Диск в игре | 128 байт журнала раз в 10 минут |
| Диск при выходе | один атомарный rewrite агрегата |
| Хуки рендера/сети | нет |

Цель «< 50 КБ» немного не достигнута: `create-fself`/CRT OpenOrbis дают
~52 КБ даже для пустого PRX; наш код добавляет ~2 КБ. Жёсткий лимит 100 КБ
соблюдён с большим запасом. Если нужен PRX < 50 КБ, потребуется другой
упаковщик/CRT, а не оптимизация этого кода.

## Сборка

### Linux / GitHub Actions (рекомендуется)

```bash
export OO_PS4_TOOLCHAIN=/path/to/OpenOrbis/PS4Toolchain
make dist
```

Результат: `dist/IV0000-PLYT00001_00-PLAYTIME00000000.pkg`.

### Windows

Нужны OpenOrbis Toolchain и LLVM 18+ (`clang.exe`, `ld.lld.exe`,
`llvm-strip.exe`).

```powershell
$env:OO_PS4_TOOLCHAIN = "C:\ps4\PS4Toolchain"
$env:LLVM_BIN = "C:\LLVM\bin"
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

### Тесты формата и сессий (host)

```bash
make -C tests test
```

Тесты не требуют PS4: проверяются CRC/структуры, v0-миграция, восстановление
осиротевшей сессии, исключение rest mode и порог коротких сессий.

## Структура репозитория

```
shared/        формат, CRC32, SFO-парсер, atomic I/O (общие для PRX и viewer)
plugin/        резидентный PRX
viewer/        homebrew-приложение (VideoOut + 8x8 шрифт)
viewer/sce_module/  libc.prx + libSceFios2.prx (обязательные stubs OpenOrbis)
sdk/           минимальный vendored GoldHEN Plugin SDK (MIT)
tests/         host-тесты
tools/         генератор шрифта
ci/            готовый GitHub Actions workflow (см. ниже)
```

### CI

`ci/build.yml` — готовый workflow: host-тесты, сборка PRX+PKG в
`openorbisofficial/toolchain`, артефакты и релиз по тегу. Скопируйте его в
`.github/workflows/build.yml` и закоммитьте. Он вынесен из `.github/` только
потому, что OAuth-токен, которым публиковался этот репозиторий, не имел
scope `workflow`; на саму сборку это не влияет.

## Ограничения

- Плагин рассчитан на userland-процесс игры через GoldHEN plugin_loader, а не
  на kernel-инъекцию.
- Название игры берётся из `param.sfo`; если его нет — показывается Title ID.
- Если игра/система убивает процесс без `exit` и без чекпоинта, теряется
  последний интервал (до `checkpoint_minutes`).
- 8x8 шрифт viewer поддерживает Latin + Cyrillic; экзотические языки
  отображаются как `?`.
- PKG не подписан Sony; установка только на консоли с GoldHEN.

## Лицензия

MIT. Vendored GoldHEN Plugin SDK — MIT, см. `sdk/LICENSE`.
`viewer/sce_sys/about/right.sprx`, `viewer/sce_module/libc.prx` и
`viewer/sce_module/libSceFios2.prx` — служебные модули из сэмплов OpenOrbis
(MIT). OpenOrbis Toolchain используется как внешний инструмент и в
репозиторий не входит.
`libc.prx`/`libSceFios2.prx` обязательны в `sce_module/`: без них PS4
завершает homebrew с `PRX_SCE_MODULE_LOAD_ERROR` ещё до `main`.
















