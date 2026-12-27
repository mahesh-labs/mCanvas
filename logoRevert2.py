import os
from pathlib import Path

# --- CONFIGURATION ---
BASE_DIR = Path(__file__).resolve().parent

def restore_assets():
    print("Starting restoration process...")
    restored_count = 0
    error_count = 0

    # Search the entire directory tree for files containing "_backup"
    for backup_path in BASE_DIR.rglob("*_backup*"):
        # We only care about PNGs and ICOs
        if backup_path.suffix.lower() not in ['.png', '.ico']:
            continue

        try:
            # 1. Determine the original filename
            # Example: krita_backup.ico -> krita.ico
            original_name = backup_path.name.replace("_backup", "")
            original_path = backup_path.with_name(original_name)

            # 2. Delete the newly generated file if it exists
            if original_path.exists():
                os.remove(original_path)
            
            # 3. Rename the backup file back to the original name
            backup_path.rename(original_path)
            
            # Print a clean, relative path for the console output
            rel_dir = original_path.parent.relative_to(BASE_DIR)
            print(f"Restored: {original_name} in {rel_dir}")
            restored_count += 1

        except Exception as e:
            print(f"Error restoring {backup_path.name}: {e}")
            error_count += 1

    print("-" * 40)
    print("Restoration Complete!")
    print(f"Successfully restored: {restored_count} files")
    print(f"Errors encountered: {error_count}")

if __name__ == "__main__":
    print("WARNING: This will delete the current icons and restore the '_backup' files.")
    confirm = input("Proceed? (y/n): ")
    if confirm.lower() == 'y':
        restore_assets()
    else:
        print("Restoration cancelled.")