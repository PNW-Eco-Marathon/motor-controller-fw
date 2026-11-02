#---------------------------------------------------------------------------------------
# Application tasks: one folder per task, each folder builds its own library.
# Add a new task: create src/tasks/<folder>/ with its CMakeLists.txt, then add it below.
#---------------------------------------------------------------------------------------
add_subdirectory(current_measyrement)
add_subdirectory(motor_control)
# add_subdirectory(canbus_task)          # enable once the folder has a CMakeLists.txt

# Everything main.c needs: link 'tasks' and all task libraries come with it
add_library(tasks INTERFACE)
target_link_libraries(tasks INTERFACE
    current_measurement
    motor_control)
