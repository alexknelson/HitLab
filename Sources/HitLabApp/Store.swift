import Capture
import Foundation
import SQLite3

/// Hitters and hits, in one SQLite file on this Mac.
final class Store {
    private var db: OpaquePointer?

    init(path: String) throws {
        guard sqlite3_open(path, &db) == SQLITE_OK else { throw Problem("Could not open the hit history.") }
        try run("""
            CREATE TABLE IF NOT EXISTS hitters (id INTEGER PRIMARY KEY, name TEXT NOT NULL, age TEXT NOT NULL)
            """)
        try run("""
            CREATE TABLE IF NOT EXISTS hits (id INTEGER PRIMARY KEY, hitter INTEGER NOT NULL, session INTEGER NOT NULL,
              at INTEGER NOT NULL, field TEXT NOT NULL, result TEXT NOT NULL, exit_mph REAL NOT NULL, launch_deg REAL NOT NULL,
              spray_deg REAL NOT NULL, distance_ft REAL NOT NULL, quality INTEGER NOT NULL, direction_measured INTEGER NOT NULL)
            """)
        try run("CREATE INDEX IF NOT EXISTS hits_by_hitter ON hits (hitter, at)")
    }

    deinit { sqlite3_close(db) }

    func hitters() throws -> [[String: Any]] { try run("SELECT id, name, age FROM hitters ORDER BY name COLLATE NOCASE") }

    func addHitter(name: String, age: String) throws -> [String: Any] {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { throw Problem("Enter a name.") }
        try run("INSERT INTO hitters (name, age) VALUES (?, ?)", [trimmed, age])
        return ["id": Int(sqlite3_last_insert_rowid(db)), "name": trimmed, "age": age]
    }

    func hits(hitter: Int) throws -> [[String: Any]] {
        try run("SELECT * FROM hits WHERE hitter = ? ORDER BY at DESC, id DESC", [hitter])
    }

    private static let columns = ["hitter", "session", "at", "field", "result", "exit_mph", "launch_deg", "spray_deg",
                                  "distance_ft", "quality", "direction_measured"]

    func saveHit(_ hit: [String: Any]) throws {
        let values = try Store.columns.map { key -> Any in
            guard let v = hit[key] else { throw Problem("Hit is missing \(key).") }
            return v
        }
        try run("INSERT INTO hits (\(Store.columns.joined(separator: ", "))) VALUES (\(values.map { _ in "?" }.joined(separator: ", ")))", values)
    }

    @discardableResult
    private func run(_ sql: String, _ values: [Any] = []) throws -> [[String: Any]] {
        var statement: OpaquePointer?
        defer { sqlite3_finalize(statement) }
        func check(_ ok: Bool) throws { if !ok { throw Problem("History error: \(String(cString: sqlite3_errmsg(db)))") } }
        try check(sqlite3_prepare_v2(db, sql, -1, &statement, nil) == SQLITE_OK)
        for (i, value) in values.enumerated() {
            let at = Int32(i + 1)
            switch value {
            case let s as String:
                try check(sqlite3_bind_text(statement, at, s, -1, unsafeBitCast(-1, to: sqlite3_destructor_type.self)) == SQLITE_OK)
            case let n as NSNumber where CFNumberIsFloatType(n):
                try check(sqlite3_bind_double(statement, at, n.doubleValue) == SQLITE_OK)
            case let n as NSNumber:
                try check(sqlite3_bind_int64(statement, at, n.int64Value) == SQLITE_OK)
            default: throw Problem("Cannot save that value.")
            }
        }
        var rows: [[String: Any]] = []
        while true {
            let code = sqlite3_step(statement)
            if code == SQLITE_DONE { return rows }
            try check(code == SQLITE_ROW)
            var row: [String: Any] = [:]
            for c in 0..<sqlite3_column_count(statement) {
                let name = String(cString: sqlite3_column_name(statement, c))
                switch sqlite3_column_type(statement, c) {
                case SQLITE_INTEGER: row[name] = Int(sqlite3_column_int64(statement, c))
                case SQLITE_FLOAT: row[name] = sqlite3_column_double(statement, c)
                default: row[name] = sqlite3_column_text(statement, c).map { String(cString: $0) } ?? ""
                }
            }
            rows.append(row)
        }
    }
}
