import os
from pathlib import Path

# --- CONFIGURATION ---
BASE_DIR = Path(__file__).resolve().parent

def restore_backups():
    print("Starting restoration process...")
    restored_count = 0
    error_count = 0

    # Search recursively for any file with "_backup" in its name
    for backup_path in BASE_DIR.rglob("*_backup*"):
        try:
            # Determine the original filename
            # Example: krita_backup.ico -> krita.ico
            original_name = backup_path.name.replace("_backup", "")
            original_path = backup_path.with_name(original_name)

            # 1. Remove the modified/generated file if it exists
            if original_path.exists():
                os.remove(original_path)
            
            # 2. Rename the backup to the original name
            backup_path.rename(original_path)
            
            print(f"Restored: {original_name}")
            restored_count += 1

        except Exception as e:
            print(f"Error restoring {backup_path.name}: {e}")
            error_count += 1

    print("-" * 30)
    print(f"Restoration complete.")
    print(f"Successfully restored: {restored_count}")
    print(f"Errors encountered: {error_count}")

if __name__ == "__main__":
    # Safety check: Confirm with the user before proceeding
    confirm = input("This will delete current icons and restore backups. Proceed? (y/n): ")
    if confirm.lower() == 'y':
        restore_backups()
    else:
        print("Restoration cancelled.")