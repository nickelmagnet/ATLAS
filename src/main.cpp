#include "db.h"
#include "cli.h"
#include <iostream>
#include <filesystem>

int main(int argc, char** argv) {
    
    const std::string db_path = "atlas.db";
    const std::string schema_path = "../schema.sql";

    try {
        Database db(db_path);

        if (std::filesystem::exists(schema_path)) {
            db.init_schema(schema_path);
        }
        else {
            std::cerr << "Warning: schema.sql not found at " << schema_path
                << " — assuming DB already initialized.\n";
        }
        db.sync_recurring();
        return run_cli(argc, argv, db);
    }
    catch (const std::exception& e) {
        std::cerr << "atlas error: " << e.what() << "\n";
        return 1;
    }
}
