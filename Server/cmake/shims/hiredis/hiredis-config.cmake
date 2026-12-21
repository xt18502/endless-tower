# Compatibility shim for distributions that install hiredis as
# HiredisConfig.cmake (capital H), while redis-plus-plus calls
# find_dependency(hiredis).
#
# redis-plus-plus links the absolute libhiredis path in its exported targets and
# its public headers do not include hiredis, so declaring the package found is
# sufficient. Do not call find_package(Hiredis) here: on case-sensitive config
# lookup, "Hiredis" also matches this lowercase shim and recurses.

set(hiredis_FOUND TRUE)
