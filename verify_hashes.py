import hashlib
import sqlite3
from pathlib import Path

project_root = Path(r"E:\AmbujWorks\JEE_NEET_Lecture_Generator")
database = project_root / ".codescope" / "index.db"

connection = sqlite3.connect(database)

rows = connection.execute("""
    SELECT relative_path, content_hash
    FROM files
    WHERE project_id = 1
    ORDER BY relative_path
""").fetchall()

print(f"Total indexed files: {len(rows)}")

verified = 0
failed = 0
empty = 0

for relative_path, stored_hash in rows:
    if not stored_hash:
        empty += 1
        continue

    file_path = project_root / relative_path

    if not file_path.is_file():
        print(f"MISSING: {relative_path}")
        failed += 1
        continue

    actual_hash = hashlib.sha256(file_path.read_bytes()).hexdigest()

    if actual_hash == stored_hash:
        print(f"PASS: {relative_path}")
        verified += 1
    else:
        print(f"FAIL: {relative_path}")
        print(f"  Stored:   {stored_hash}")
        print(f"  Expected: {actual_hash}")
        failed += 1

    if verified + failed >= 5:
        break

print("\n--- Verification Summary ---")
print(f"Passed: {verified}")
print(f"Failed: {failed}")
print(f"Empty hashes encountered: {empty}")

connection.close()