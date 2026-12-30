foreach(test draw2d draw3d targets shaders)
  add_executable(${test} ${test}.cpp)
  target_link_libraries(${test} PRIVATE irrlicht)

  foreach(backend vulkan gl)
    add_test(NAME ${test}_${backend} COMMAND ${test})
    set_tests_properties(${test}_${backend} PROPERTIES
      ENVIRONMENT "IRR_HEADLESS=1;IRR_BACKEND=${backend};IRR_GPU_DEBUG=1;IRR_FRAMES=100"
      TIMEOUT 60)
  endforeach()
endforeach()
