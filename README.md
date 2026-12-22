# 🐱 Копилка — личный финансовый учёт на C++

C++17-сервер отдаёт веб-интерфейс (HTML/CSS/Vanilla JS) и хранит данные пользователей в БД.

```
kopilka/
├── CMakeLists.txt
├── schema.sql              # схема БД (SQLite) — применяется сервером при старте
├── schema.postgres.sql     # та же модель для PostgreSQL/Supabase + политики RLS
├── src/main.cpp            # точка входа приложения
├── src/config/             # конфигурация
├── src/server/             # HTTP-сервер, парсер запросов, Router и Routes
├── src/controllers/        # обработчики авторизации, финансов и статики
├── src/services/           # AuthService, SessionManager, RateLimiter
├── src/database/           # доступ к SQLite
├── src/http/               # HTTP-модели, статусы и ResponseWriter
├── src/utils/              # JSON, криптография, HTTP и даты
├── tests/                  # модульные тесты
├── docs/                   # UML-диаграммы
└── public/
    ├── index.html
    ├── style.css
    └── app.js              # весь интерфейс, графики, OCR
```

## Сборка и запуск на Windows (MSYS2)

1. Установите MSYS2 с https://www.msys2.org (по умолчанию в `C:\msys64`).
2. Запустите из меню «Пуск» **MSYS2 MINGW64** (именно он, не UCRT/CLANG) и выполните:
   ```bash
   pacman -S --needed mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-sqlite3 mingw-w64-x86_64-openssl
   ```
3. Перейдите в папку проекта (диск C: это `/c`) и соберите:
   ```bash
   cd /c/Users/ВашеИмя/Downloads/kopilka
   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   ```
4. Запустите из корня проекта и откройте http://127.0.0.1:8080
   ```bash
   ./build/kopilka.exe
   ```
Запускать нужно из терминала MSYS2 MINGW64: там лежат нужные DLL. Остановка — `Ctrl+C`.

### Visual Studio (CMake)

1. Установите workload **Desktop development with C++** и компонент CMake.
2. Установите зависимости SQLite и OpenSSL, например через vcpkg:
   ```powershell
   vcpkg install sqlite3:x64-windows openssl:x64-windows
   ```
3. Откройте корневую папку проекта через **File → Open → Folder**. Если vcpkg не подключён глобально, укажите в настройках CMake параметр `CMAKE_TOOLCHAIN_FILE` с путём к `vcpkg/scripts/buildsystems/vcpkg.cmake`.
4. Выберите конфигурацию x64-Debug или x64-Release и соберите цель `kopilka`. Тесты запускаются через CTest.

Для Linux: `sudo apt install build-essential cmake libsqlite3-dev libssl-dev`, затем те же `cmake`-команды без `-G Ninja`.

### Настройки (переменные окружения)
| Переменная | По умолчанию | Назначение |
|---|---|---|
| `PORT` | `8080` | порт |
| `KOPILKA_BIND` | `127.0.0.1` | адрес; `0.0.0.0` — открыть в сети |
| `KOPILKA_DB` | `kopilka.db` | файл базы SQLite |
| `KOPILKA_PUBLIC` | `public` | папка со статикой |
| `KOPILKA_SCHEMA` | `schema.sql` | файл схемы |

## API
| Метод | Путь | Описание |
|---|---|---|
| POST | `/api/register` | `{name,email,password,password2}` → `{token,user,data}`; создаёт аккаунт с базовыми категориями |
| POST | `/api/login` | `{email,password}` → `{token,user,data}` |
| GET | `/api/data` | (Bearer) → `{user,data,updated_at}` |
| POST/PUT | `/api/sync` (или `/api/data`) | (Bearer) тело — JSON-документ данных пользователя |
| POST | `/api/logout` | (Bearer) завершает сессию |

## Архитектура серверной части

- `main.cpp` загружает конфигурацию и запускает сервер.
- `HttpServer` управляет TCP-соединениями, `RequestParser` разбирает входящие HTTP-запросы.
- `Router` хранит пары HTTP-метод/путь и вызывает обработчики; `Routes` регистрирует API-маршруты.
- `ResponseWriter` централизованно формирует HTTP-ответы и защитные заголовки; `HttpStatus` хранит текстовые представления статусов.
- Контроллеры делегируют бизнес-операции сервисам и базе данных.
- `Database` инкапсулирует работу с SQLite и параметризованными запросами.
- Вспомогательные функции сгруппированы по назначению в `utils/`.

## Безопасность
- Пароли: PBKDF2-HMAC-SHA256, 150 000 итераций, случайная соль; сравнение за постоянное время.
- Сессии: случайный 256-битный токен; в БД хранится только его SHA-256; срок 30 дней.
- Ограничение перебора: 10 неудачных попыток входа/регистрации с одного IP за 5 минут → 429.
- Вывод пользовательского текста везде экранируется (XSS); CSP запрещает инлайн-скрипты.
- Защита от выхода за пределы `public/` (path traversal), лимит тела запроса 6 МБ.
- Сервер слушает только localhost. Для публикации в интернет поставьте перед ним HTTPS-прокси (nginx/Caddy).

## Заметки
- OCR (Tesseract.js) и графики (Chart.js) подгружаются с CDN jsdelivr, при первом сканировании
  браузер скачивает языковые данные (рус+англ). Фото чека никуда не отправляется.
- Синхронизация — «последняя запись побеждает»: при работе с двух устройств одновременно
  побеждает последнее сохранение.
- Переезд на PostgreSQL/Supabase: модель данных та же (`profiles` + `user_finance_data.data`
  как JSONB), см. `schema.postgres.sql`.


## Изменения модели данных
- Раздел «Подписки» в интерфейсе переименован в «Регулярные платежи». Старые записи `subscriptions` сохраняются и автоматически отображаются как тип «Подписка».
- Для регулярного платежа поддерживаются типы: подписка, коммунальные услуги, связь и интернет, аренда жилья, кредит/рассрочка и другое.
- Регулярные платежи остаются плановыми записями: они не создают расход автоматически. Фактическая оплата отдельно фиксируется в «Операциях», чтобы не было двойного учёта.
- Бюджеты хранятся внутри финансового JSON-документа конкретного пользователя (`user_finance_data.user_id`). Сервер загружает и сохраняет этот документ только для владельца авторизованной сессии.


## Сборка и запуск модульных тестов

Тесты входят в CMake-проект и запускаются через CTest:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

Тесты проверяют разбор плоского JSON, обработку некорректных строк, экранирование JSON и проверку адреса электронной почты. UML-диаграммы находятся в `docs/class_diagram.puml`, `docs/class_diagram.dot` и `docs/class_diagram.png`.
