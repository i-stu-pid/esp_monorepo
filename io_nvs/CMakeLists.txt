idf_component_register(
    SRCS
        "io_nvs.c"
    INCLUDE_DIRS
        "include"
    REQUIRES
        nvs_flash
)
