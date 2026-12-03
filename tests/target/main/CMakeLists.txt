idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES kode fck fck_sys
)

# Keep fck_target_all, and with it every call it names (main.c).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u fck_target_all")
