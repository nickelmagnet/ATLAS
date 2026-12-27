#include "db.h"
#include "cli.h"
#include <iostream>

int main(int argc, char** argv) {
    
    const std::string db_path = "atlas.db";

    try {
        Database db(db_path);
        db.init_schema();
        db.sync_recurring();
        return run_cli(argc, argv, db);
    }
    catch (const std::exception& e) {
        std::cerr << "atlas error: " << e.what() << "\n";
        return 1;
    }
}
