cmake_minimum_required(VERSION 3.24)

project(vulkan-starter-app LANGUAGES C CXX)

include(FetchContent)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    set(lab_compile_options /W4 /wd4201 /utf-8)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    set(lab_compile_options -Wall -Wextra -Wno-missing-field-initializers)
endif()

find_package(Vulkan 1.4.321 REQUIRED OPTIONAL_COMPONENTS glslc glslangValidator)
if(TARGET Vulkan::glslc)
    set(shader_compiler Vulkan::glslc)
    set(shader_options --target-env=vulkan1.3)
elseif(TARGET Vulkan::glslangValidator)
    set(shader_compiler Vulkan::glslangValidator)
    set(shader_options -V --target-env vulkan1.3)
else()
    message(FATAL_ERROR "Install glslc or glslangValidator from the Vulkan SDK.")
endif()

set(GLFW_LIBRARY_TYPE STATIC)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_BUILD_DOCS OFF)
set(GLFW_INSTALL OFF)
set(GLM_BUILD_LIBRARY OFF CACHE BOOL "" FORCE)

FetchContent_Declare(glfw
    GIT_REPOSITORY https://github.com/glfw/glfw.git
    GIT_TAG 3.5.1
    GIT_SHALLOW TRUE
)

FetchContent_Declare(vk-bootstrap
    GIT_REPOSITORY https://github.com/charles-lunarg/vk-bootstrap.git
    GIT_TAG v1.4.321
    GIT_SHALLOW TRUE
)

FetchContent_Declare(VulkanMemoryAllocator
    GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git
    GIT_TAG v3.4.0
    GIT_SHALLOW TRUE
)

FetchContent_Declare(glm
    GIT_REPOSITORY https://github.com/g-truc/glm.git
    GIT_TAG 1.0.1
    GIT_SHALLOW TRUE
)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9
    GIT_SHALLOW TRUE
)

FetchContent_Declare(stb
    URL https://codeload.github.com/nothings/stb/zip/f0569113c93ad095470c54bf34a17b36646bbbb5
)

FetchContent_MakeAvailable(glfw vk-bootstrap VulkanMemoryAllocator glm imgui stb)

add_library(lab_framework STATIC
    source/graphics_internal.cpp
    source/graphics.cpp
    source/texture_reader.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
)
if(MSVC)
    target_compile_options(lab_framework PRIVATE /wd4201 /utf-8)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(lab_framework PRIVATE -Wno-nullability-completeness)
endif()
target_include_directories(lab_framework PUBLIC "${imgui_SOURCE_DIR}" PRIVATE "${stb_SOURCE_DIR}")
target_link_libraries(lab_framework PUBLIC
    glfw Vulkan::Vulkan vk-bootstrap::vk-bootstrap GPUOpen::VulkanMemoryAllocator glm::glm
)

set(runtime_dir "${CMAKE_CURRENT_BINARY_DIR}/bin")
configure_file(texture.png "${runtime_dir}/texture.png" COPYONLY)

function(compile_shader source output number)
    set(source_path "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${source}")
    add_custom_command(
        OUTPUT "${runtime_dir}/${output}"
        COMMAND ${shader_compiler} ${shader_options} "-DLAB=${number}"
                "${source_path}" -o "${runtime_dir}/${output}"
        DEPENDS "${source_path}"
        VERBATIM
    )
endfunction()

foreach(number RANGE 1 4)
    set(target "lab${number}")
    compile_shader(basic.vert "${target}.vert.spv" ${number})
    compile_shader(basic.frag "${target}.frag.spv" ${number})
    set(shader_files "${runtime_dir}/${target}.vert.spv" "${runtime_dir}/${target}.frag.spv")
    if(number EQUAL 4)
        compile_shader(shadow.vert "shadow.vert.spv" 4)
        list(APPEND shader_files "${runtime_dir}/shadow.vert.spv")
    endif()

    add_custom_target(${target}_shaders DEPENDS ${shader_files})
    add_executable(${target} source/main.cpp source/application.cpp)
    add_dependencies(${target} ${target}_shaders)
    target_compile_options(${target} PRIVATE ${lab_compile_options})
    target_compile_definitions(${target} PRIVATE LAB=${number} GLM_FORCE_DEPTH_ZERO_TO_ONE)
    target_link_libraries(${target} PRIVATE lab_framework)
    set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${runtime_dir}/$<0:>")
endforeach()
