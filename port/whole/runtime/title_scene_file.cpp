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
        ".balign 32\n"
        ".global re4_title_words_file\n"
        ".hidden re4_title_words_file\n"
        "re4_title_words_file:\n"
        ".incbin \"" RE4_TITLE_WORDS "\"\n"
        ".global re4_title_words_end\n"
        ".hidden re4_title_words_end\n"
        "re4_title_words_end:\n"
        ".balign 32\n"
        ".global re4_option_words_file\n"
        ".hidden re4_option_words_file\n"
        "re4_option_words_file:\n"
        ".incbin \"" RE4_OPTION_WORDS "\"\n"
        ".global re4_option_words_end\n"
        ".hidden re4_option_words_end\n"
        "re4_option_words_end:\n"
        ".balign 32\n"
        ".global re4_card_words_file\n"
        ".hidden re4_card_words_file\n"
        "re4_card_words_file:\n"
        ".incbin \"" RE4_CARD_WORDS "\"\n"
        ".global re4_card_words_end\n"
        ".hidden re4_card_words_end\n"
        "re4_card_words_end:\n"
        ".balign 32\n"
        ".global re4_shortcut_icons_file\n"
        ".hidden re4_shortcut_icons_file\n"
        "re4_shortcut_icons_file:\n"
        ".incbin \"" RE4_SHORTCUT_ICONS "\"\n"
        ".global re4_shortcut_icons_end\n"
        ".hidden re4_shortcut_icons_end\n"
        "re4_shortcut_icons_end:\n"
        ".balign 32\n"
        ".global re4_card_scene_file\n"
        ".hidden re4_card_scene_file\n"
        "re4_card_scene_file:\n"
        ".incbin \"" RE4_CARD_SCENE "\"\n"
        ".global re4_card_scene_end\n"
        ".hidden re4_card_scene_end\n"
        "re4_card_scene_end:\n"
        ".previous\n");
extern "C" const unsigned char re4_title_scene_file[], re4_title_scene_end[], re4_title_words_file[], re4_title_words_end[];

extern "C" const unsigned char* re4_title_scene_data(unsigned* size)
{
    *size = (unsigned) (re4_title_scene_end - re4_title_scene_file);
    return re4_title_scene_file;
}

// the words of the title's own menu (runtime/title_menu.cpp; RE4_TITLE_WORDS: data/title-words.bin)
extern "C" const unsigned char* re4_title_words_data(unsigned* size)
{
    *size = (unsigned) (re4_title_words_end - re4_title_words_file);
    return re4_title_words_file;
}

// the options' words (runtime/options_menu.cpp; RE4_OPTION_WORDS: data/option-words.bin)
extern "C" const unsigned char re4_option_words_file[], re4_option_words_end[];
extern "C" const unsigned char* re4_option_words_data(unsigned* size)
{
    *size = (unsigned) (re4_option_words_end - re4_option_words_file);
    return re4_option_words_file;
}

// the words of the saved games' list (runtime/card_list.cpp; RE4_CARD_WORDS: data/card-words.bin)
extern "C" const unsigned char re4_card_words_file[], re4_card_words_end[];
extern "C" const unsigned char* re4_card_words_data(unsigned* size)
{
    *size = (unsigned) (re4_card_words_end - re4_card_words_file);
    return re4_card_words_file;
}

// the shortcut cross' shapes (runtime/shortcuts.cpp; RE4_SHORTCUT_ICONS: data/shortcut-icons.bin)
extern "C" const unsigned char re4_shortcut_icons_file[], re4_shortcut_icons_end[];
extern "C" const unsigned char* re4_shortcut_icons_data(unsigned* size)
{
    *size = (unsigned) (re4_shortcut_icons_end - re4_shortcut_icons_file);
    return re4_shortcut_icons_file;
}

// the desk behind the saved games (runtime/card_list.cpp; RE4_CARD_SCENE: data/card-scene.bin)
extern "C" const unsigned char re4_card_scene_file[], re4_card_scene_end[];
extern "C" const unsigned char* re4_card_scene_data(unsigned* size)
{
    *size = (unsigned) (re4_card_scene_end - re4_card_scene_file);
    return re4_card_scene_file;
}
