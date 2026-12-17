add_executable(hrelay main.cpp)
target_link_libraries(hrelay PRIVATE hproto)
target_compile_definitions(hrelay PRIVATE
    HOTSPOT_SERVER_CERT="${CMAKE_SOURCE_DIR}/certs/server-cert.pem"
    HOTSPOT_SERVER_KEY="${CMAKE_SOURCE_DIR}/certs/server-key.pem"
)
