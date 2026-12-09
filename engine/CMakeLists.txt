# The Tzulator audio engine. Plain C++17, no JUCE, no plugin code.
# Later plugins can reuse this folder (through-zero core, syncs, wavefolder, band-limiting, decimator, voices).

add_library(tzulator_engine STATIC
    src/Engine.cpp
    src/Osc.cpp
    src/Core.cpp
    src/Decimator.cpp
)

target_include_directories(tzulator_engine PUBLIC include)
target_compile_features(tzulator_engine PUBLIC cxx_std_17)

if(TZULATOR_BUILD_TESTS)
    add_executable(tzulator_engine_test tests/engine_test.cpp)
    target_link_libraries(tzulator_engine_test PRIVATE tzulator_engine)
    add_test(NAME engine COMMAND tzulator_engine_test)
endif()
