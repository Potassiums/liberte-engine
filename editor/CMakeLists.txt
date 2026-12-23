# The editor: a program on top of the engine. Nothing in engine/ or runtime/ may include or link anything from here.
add_executable(editor Editor/Main.cpp)
ApplyProjectOptions(editor)
target_link_libraries(editor PRIVATE engine)
