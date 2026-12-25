# cpp-file-transfer

Консольные **клиент** и **сервер** для передачи файлов по TCP/IP (IPv4) на C++.
Учебный проект: от текстового протокола через код-ревью — к бинарному протоколу,
защите от DoS и сборке под Windows и Linux.

## Возможности

- Два режима: **GET** (скачать файл с сервера) и **PUT** (загрузить файл на сервер).
- Сервер обслуживает несколько клиентов одновременно (`std::thread` + `detach`).
- Бинарный заголовок фиксированного размера (`#pragma pack(1)`, сетевой порядок байтов).
- Ограничения против DoS: размер чанка 1…1 МиБ, размер файла проверяется до чтения данных.
- Атомарное сохранение: данные пишутся в `.tmp`, итоговый файл появляется только после
  полного приёма (`rename` в POSIX, `MoveFileExA(MOVEFILE_REPLACE_EXISTING)` в Windows).
- `SIGINT` (Ctrl-C): клиент закрывает сокет и удаляет `.tmp`, сервер закрывает слушающий и все
  активные сокеты и завершается (в том числе в Windows, где `accept` не прерывается сигналом).
- Linux/Termux: `libfs_ops.so` — раннее связывание, `libprogress.so` — позднее (`dlopen`).
- Windows (MinGW-w64): статическая линковка (`-static -static-libgcc -static-libstdc++`),
  файлы открываются в бинарном режиме (`O_BINARY`).
- Прогресс-бар: на Linux — `src/progress.c` в составе `libprogress.so`; на Windows — своя
  реализация `src/progress_win.c` прямо в exe: полоса `█░`, процент, переданный объём и скорость
  (`\r` перерисовывает строку на месте; вывод идёт через `WriteConsoleW`, а при перенаправлении
  в файл/канал — ASCII-полоса `#-`).

## Скриншоты

Реальная сессия на Windows 10 (PowerShell, сборка MinGW-w64): загрузка файла 32 МиБ на сервер
(PUT), скачивание обратно (GET), ответ на запрос несуществующего файла и сверка MD5.

![Клиент: PUT, GET, ошибка и проверка MD5](docs/screenshot-client.png)

Прогресс-бар во время передачи (тот же PUT, кадр снят в процессе, чанки 2048 байт):

![Клиент: прогресс-бар во время передачи](docs/screenshot-progress.png)

![Сервер: запуск и остановка по Ctrl+C](docs/screenshot-server.png)

## Протокол

Каждый запрос начинается с 12-байтного заголовка (все поля — `uint32_t` в big-endian):

```
struct FileTransferHeader {   // #pragma pack(1)
    uint32_t command;     // 1 = CMD_GET, 2 = CMD_PUT
    uint32_t file_size;   // размер файла; для GET = 0 (неизвестен заранее)
    uint32_t chunk_size;  // размер порции, 1..1048576
};
```

Сразу за заголовком идёт путь к файлу — строка с нулевым терминатором (до 511 байт).

**GET (сервер → клиент):**

```
Клиент → Сервер:  header(CMD_GET, 0, chunk) + "путь\0"
Сервер → Клиент:  "SIZE <размер>\n" + бинарные данные
```

**PUT (клиент → сервер):**

```
Клиент → Сервер:  header(CMD_PUT, size, chunk) + "путь\0"
Сервер → Клиент:  "READY\n"
Клиент → Сервер:  бинарные данные
Сервер → Клиент:  "DONE\n"  (или "ERROR ...\n")
```

При ошибке сервер отвечает строкой `ERROR <причина>\n` и закрывает соединение.

## Сборка

### Linux / Termux

```bash
make            # соберёт libfs_ops.so, libprogress.so, server, client
./server -p 4040
LD_LIBRARY_PATH=. ./client -p 4040 -chunk 4096 \
    -src 127.0.0.1:/tmp/file_src -dst /tmp/file_dst
```

Нужны `g++` (C++17), `gcc`, `make`. В Termux: `pkg install clang make`.

### Windows (MinGW-w64, MSYS2 UCRT64)

```powershell
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
mingw32-make        # соберёт server.exe и client.exe (статически, ~3 МБ каждый)
.\server.exe -p 4040
.\client.exe -p 4040 -chunk 4096 -src C:\tmp\file_src -dst 127.0.0.1:received.bin
.\client.exe -p 4040 -chunk 4096 -src 127.0.0.1:received.bin -dst C:\tmp\file_dst
```

Пути с буквой диска (`C:\...`) поддерживаются: `parse_host_path` отличает их от `хост:путь`.
Относительный путь на стороне сервера считается от его рабочего каталога.

## Аргументы клиента

| Ключ | Значение |
|---|---|
| `-p <port>` | порт сервера (по умолчанию 8080) |
| `-chunk <bytes>` | размер порции (по умолчанию 4096; максимум 1 МиБ) |
| `-src <IP:PATH \| PATH>` | источник: `IP:путь` — режим GET, иначе локальный файл для PUT |
| `-dst <PATH \| IP:PATH>` | назначение: локальный путь для GET или `IP:путь` для PUT |

## Проверено (Windows, MinGW-w64 g++ 16.2)

| Сценарий | Результат |
|---|---|
| PUT + GET файла 300 000 Б (случайные байты, есть `0x1A` и CRLF), чанки 4096 / 8192 | MD5 совпали |
| PUT + GET файла 5 МиБ, чанки 65536 / 4096 | MD5 совпали |
| Передача поверх существующего файла с тем же именем | файл перезаписан, MD5 совпал |
| GET несуществующего файла | `Server error: ERROR File not found`, код возврата 1 |
| Абсолютные Windows-пути (`C:\...`) | работают |
| Ctrl+C на сервере (Windows) | сокет-приёмник закрывается в обработчике, `accept` возвращает ошибку, `Server stopped.`, код возврата 0 |
| Прогресс-бар (Windows) | полоса `█░`, процент, объём (`MiB`) и скорость (`MiB/s`), строка обновляется на месте; при перенаправлении вывода — ASCII-полоса `#-` |
| PUT 32 МиБ, чанк 2048 (Windows) | `100%  32.00 MiB / 32.00 MiB`, ~7,3 МиБ/с, `File successfully sent.`, MD5 совпал (см. скриншоты) |

## Ограничения

- `file_size` — `uint32_t`, то есть файлы до 4 ГиБ; для больших нужен `uint64_t`.
- Нет аутентификации и шифрования — только для доверенной локальной сети.
- Сервер пишет по присланному клиентом пути без песочницы: не выставлять в интернет.
- Прогресс на Windows и Linux выглядит по-разному: на Linux `libprogress.so` печатает строку
  `Progress: N% [transferred/total bytes]`, на Windows — полосу, объём и скорость.
- `fs_read_chunk`/`fs_write_chunk` открывают файл на каждый чанк — просто, но не быстро.

## Структура

```
├── Makefile              # Linux: .so + server/client; Windows: статические .exe
├── docs/                 # скриншоты терминала для README
├── include/
│   ├── fs_ops.h          # файловые операции (раннее связывание на Linux)
│   ├── progress.h        # печать прогресса (позднее связывание на Linux)
│   └── protocol.h        # FileTransferHeader, CMD_GET/CMD_PUT, htonl/ntohl
├── src/
│   ├── fs_ops.c          # open/pread/pwrite/rename + O_BINARY и MoveFileExA для Windows
│   ├── progress.c        # print_progress (Linux, libprogress.so)
│   ├── progress_win.c    # print_progress для Windows: полоса, процент, объём, скорость
│   ├── server.cpp        # сервер: приём соединений, GET/PUT
│   └── client.cpp        # клиент: разбор аргументов, GET/PUT, SIGINT
└── test_input.txt / test_output.txt
```
