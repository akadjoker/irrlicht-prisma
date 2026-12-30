# The examples load ../../media, run them from their own folder.
function(irrlicht_example name folder)
  add_executable(${name} ${folder}/main.cpp)
  target_link_libraries(${name} PRIVATE irrlicht)
  set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endfunction()

irrlicht_example(01.HelloWorld 01.HelloWorld)
irrlicht_example(05.UserInterface 05.UserInterface)
irrlicht_example(06.2DGraphics 06.2DGraphics)
