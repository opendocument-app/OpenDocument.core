add_executable(meta src/meta.cpp)
target_link_libraries(meta
        PRIVATE
        odr
        nlohmann_json::nlohmann_json
)
target_include_directories(meta
        PRIVATE
        ../src
)

add_executable(translate src/translate.cpp)
target_link_libraries(translate
        PRIVATE
        odr
)

add_executable(translate_text src/translate_text.cpp)
target_link_libraries(translate_text
        PRIVATE
        odr
)

add_executable(back_translate src/back_translate.cpp)
target_link_libraries(back_translate
        PRIVATE
        odr
)
target_include_directories(back_translate
        PRIVATE
        ../src
)

if (ODR_WITH_HTTP_SERVER)
    add_executable(server src/server.cpp)
    target_link_libraries(server
            PRIVATE
            odr
            httplib::httplib
    )
    target_include_directories(server
            PRIVATE
            ../src
    )
endif ()
