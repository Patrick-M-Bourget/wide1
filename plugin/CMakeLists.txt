# Keep host identity stable across releases.
plugkit_add_effect(wide1
    PRODUCT_NAME "wide1"
    COMPANY_NAME "Patrick Bourget"
    BUNDLE_ID "com.pbourget.wide1"
    PLUGIN_MANUFACTURER_CODE Pmbg
    PLUGIN_CODE Wd01
    UI_MODULE core
    VST3_CATEGORIES "Pitch Shift" Spatial
    CLAP_FEATURES pitch-shifter
    LTO "${WIDE1_LTO}"
    STRIP "${WIDE1_STRIP}")

target_include_directories(wide1 PRIVATE "${plugkit_SOURCE_DIR}/gallery")
