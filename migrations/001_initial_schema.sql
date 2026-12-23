PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS datasets (
    id TEXT PRIMARY KEY,
    kind TEXT NOT NULL CHECK(kind IN ('holiday', 'thaban')),
    year INTEGER NOT NULL,
    revision INTEGER NOT NULL,
    sha256 TEXT NOT NULL,
    source TEXT,
    status TEXT NOT NULL CHECK(status IN ('draft', 'validated', 'reviewed', 'approved', 'archived')),
    raw_csv BLOB NOT NULL,
    mapping_json TEXT NOT NULL,
    reviewer TEXT,
    approved_at TEXT,
    UNIQUE(kind, year, revision)
);

CREATE TABLE IF NOT EXISTS holidays (
    id TEXT PRIMARY KEY,
    dataset_id TEXT NOT NULL REFERENCES datasets(id),
    date TEXT NOT NULL,
    name_en TEXT,
    name_mni_mtei TEXT,
    name_mni_beng TEXT,
    name_hi TEXT,
    category TEXT,
    color TEXT,
    region TEXT,
    source TEXT,
    priority INTEGER DEFAULT 0,
    row_number INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS holidays_by_date ON holidays(dataset_id, date);

CREATE TABLE IF NOT EXISTS lunar_dates (
    id TEXT PRIMARY KEY,
    dataset_id TEXT NOT NULL REFERENCES datasets(id),
    gregorian_date TEXT NOT NULL,
    lunar_month_id TEXT,
    lunar_month_mtei TEXT,
    lunar_month_beng TEXT,
    lunar_day TEXT,
    phase TEXT,
    display_mtei TEXT,
    display_beng TEXT,
    raw_label TEXT,
    remarks TEXT,
    source TEXT,
    entry_order INTEGER NOT NULL DEFAULT 0,
    is_intercalary INTEGER,
    row_number INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS lunar_by_date ON lunar_dates(dataset_id, gregorian_date, entry_order);

CREATE TABLE IF NOT EXISTS translations (
    locale TEXT NOT NULL,
    key TEXT NOT NULL,
    value TEXT NOT NULL,
    revision INTEGER NOT NULL,
    PRIMARY KEY(locale, key, revision)
);

CREATE TABLE IF NOT EXISTS templates (
    id TEXT PRIMARY KEY,
    name TEXT NOT NULL,
    version INTEGER NOT NULL,
    manifest_json TEXT NOT NULL,
    path TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS import_history (
    id TEXT PRIMARY KEY,
    dataset_id TEXT REFERENCES datasets(id),
    imported_at TEXT NOT NULL,
    report_json TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS validation_errors (
    id TEXT PRIMARY KEY,
    dataset_id TEXT REFERENCES datasets(id),
    row_number INTEGER,
    severity TEXT NOT NULL,
    code TEXT NOT NULL,
    message TEXT NOT NULL,
    resolution TEXT
);
