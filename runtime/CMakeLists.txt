# Plays an exported project. It contains no editor code.
add_executable(runtime Main.cpp)
ApplyProjectOptions(runtime)
target_link_libraries(runtime PRIVATE engine)
