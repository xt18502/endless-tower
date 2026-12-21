# Locate the MySQL/MariaDB client library and headers.
#
# MySQL Connector/C++ is not available on every platform; the server only uses
# the C API (mysql/mysql.h), so MariaDB Connector/C is an acceptable provider.
# Imported target: MySQL::MySQL

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_MYSQL QUIET mysqlclient)
endif()

find_path(MySQL_INCLUDE_DIR
    NAMES mysql/mysql.h mysql.h
    HINTS ${PC_MYSQL_INCLUDE_DIRS}
    PATH_SUFFIXES mysql mariadb
)

find_library(MySQL_LIBRARY
    NAMES mysqlclient mariadb libmysql
    HINTS ${PC_MYSQL_LIBRARY_DIRS}
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(MySQL
    REQUIRED_VARS MySQL_LIBRARY MySQL_INCLUDE_DIR
)

if(MySQL_FOUND AND NOT TARGET MySQL::MySQL)
    add_library(MySQL::MySQL UNKNOWN IMPORTED)
    set_target_properties(MySQL::MySQL PROPERTIES
        IMPORTED_LOCATION "${MySQL_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${MySQL_INCLUDE_DIR}"
    )
endif()

mark_as_advanced(MySQL_INCLUDE_DIR MySQL_LIBRARY)
