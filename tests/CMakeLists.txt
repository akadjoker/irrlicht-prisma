add_executable(draw2d draw2d.cpp)
target_link_libraries(draw2d PRIVATE irrlicht)

foreach(backend vulkan gl)
  add_test(NAME draw2d_${backend} COMMAND draw2d)
  set_tests_properties(draw2d_${backend} PROPERTIES
    ENVIRONMENT "IRR_HEADLESS=1;IRR_BACKEND=${backend};IRR_GPU_DEBUG=1;IRR_FRAMES=100"
    TIMEOUT 60)
endforeach()
