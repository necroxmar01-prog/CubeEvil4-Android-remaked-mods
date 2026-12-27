// The masks of the title menu's night scene (runtime/title_scene.cpp; RE4_TITLE_SCENE: the path of data/title-scene.bin,
// port/whole/CMakeLists.txt), built into the core as the benchmark's place is (runtime/instant_store.cpp).
__asm__(".section .rodata\n"
        ".balign 32\n"
        ".global re4_title_scene_file\n"
        ".hidden re4_title_scene_file\n"
        "re4_title_scene_file:\n"
        ".incbin \"" RE4_TITLE_SCENE "\"\n"
        ".global re4_title_scene_end\n"
        ".hidden re4_title_scene_end\n"
        "re4_title_scene_end:\n"
        ".previous\n");
extern "C" const unsigned char re4_title_scene_file[], re4_title_scene_end[];

extern "C" const unsigned char* re4_title_scene_data(unsigned* size)
{
    *size = (unsigned) (re4_title_scene_end - re4_title_scene_file);
    return re4_title_scene_file;
}
