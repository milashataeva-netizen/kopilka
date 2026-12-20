-- Копилка: схема для PostgreSQL / Supabase (справочно, для миграции с SQLite).
-- В Supabase авторизацию ведёт Supabase Auth (auth.users), поэтому
-- таблицы привязаны к auth.uid(), а доступ ограничен политиками RLS.

create table if not exists public.profiles (
    id         uuid primary key references auth.users(id) on delete cascade,
    name       text not null check (char_length(name) between 1 and 80),
    email      text not null,
    created_at timestamptz not null default now()
);

create table if not exists public.user_finance_data (
    user_id    uuid primary key references public.profiles(id) on delete cascade,
    data       jsonb not null default '{"transactions":[],"budgets":[],"goals":[],"subscriptions":[]}'::jsonb,
    updated_at timestamptz not null default now()
);

alter table public.profiles          enable row level security;
alter table public.user_finance_data enable row level security;

-- Профиль: каждый видит и меняет только свою строку
create policy "profiles_select_own" on public.profiles
    for select using (auth.uid() = id);
create policy "profiles_insert_own" on public.profiles
    for insert with check (auth.uid() = id);
create policy "profiles_update_own" on public.profiles
    for update using (auth.uid() = id) with check (auth.uid() = id);

-- Финансовые данные: каждый документ содержит бюджеты и остальные записи одного пользователя;
-- связь user_finance_data.user_id -> profiles.id обеспечивает принадлежность данных.
-- Финансовые данные: только владелец
create policy "fin_select_own" on public.user_finance_data
    for select using (auth.uid() = user_id);
create policy "fin_insert_own" on public.user_finance_data
    for insert with check (auth.uid() = user_id);
create policy "fin_update_own" on public.user_finance_data
    for update using (auth.uid() = user_id) with check (auth.uid() = user_id);
create policy "fin_delete_own" on public.user_finance_data
    for delete using (auth.uid() = user_id);

-- Автообновление updated_at
create or replace function public.touch_updated_at() returns trigger as $$
begin new.updated_at = now(); return new; end; $$ language plpgsql;

create trigger trg_fin_touch before update on public.user_finance_data
    for each row execute function public.touch_updated_at();
