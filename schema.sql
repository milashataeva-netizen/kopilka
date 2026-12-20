-- Копилка: схема БД (SQLite). Применяется сервером автоматически при старте.
-- Для PostgreSQL / Supabase см. schema.postgres.sql

CREATE TABLE IF NOT EXISTS profiles (
    id         INTEGER PRIMARY KEY AUTOINCREMENT,
    name       TEXT NOT NULL,
    email      TEXT NOT NULL UNIQUE,
    pass_hash  TEXT NOT NULL,              -- pbkdf2$итерации$соль$хеш
    created_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ','now'))
);

-- Все финансовые массивы конкретного пользователя; user_id связывает их с profiles.id.
-- Все финансовые массивы пользователя (операции, категории, бюджеты,
-- цели, регулярные платежи) лежат одним JSON-документом.
CREATE TABLE IF NOT EXISTS user_finance_data (
    user_id    INTEGER PRIMARY KEY REFERENCES profiles(id) ON DELETE CASCADE,
    data       TEXT NOT NULL CHECK (json_valid(data)),
    updated_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%SZ','now'))
);

-- Сессии: в БД хранится только SHA-256 токена.
CREATE TABLE IF NOT EXISTS sessions (
    token_hash TEXT PRIMARY KEY,
    user_id    INTEGER NOT NULL REFERENCES profiles(id) ON DELETE CASCADE,
    expires_at INTEGER NOT NULL            -- unix time
);
CREATE INDEX IF NOT EXISTS idx_sessions_user ON sessions(user_id);
