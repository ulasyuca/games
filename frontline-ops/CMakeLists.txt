cmake_minimum_required(VERSION 3.10)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(frontline C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Frontline Ops")
set(VITA_TITLEID  "FRNT00001")
set(VITA_VERSION  "01.00")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O3 -ffast-math -fno-strict-aliasing -Wall -Wno-unused-parameter")

add_executable(${PROJECT_NAME}
  src/main.c src/game.c src/bots.c src/draw.c src/hud.c
  src/render.c src/world.c src/audio.c src/plat_vita.c)

target_link_libraries(${PROJECT_NAME}
  SceDisplay_stub SceCtrl_stub SceTouch_stub SceAudio_stub ScePower_stub
  SceSysmem_stub SceKernelThreadMgr_stub SceProcessmgr_stub SceLibKernel_stub m)

vita_create_self(eboot.bin ${PROJECT_NAME} UNSAFE)
vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
  FILE sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
)
