idf_component_register(
    SRCS "main.c" "../../src/ecg.c" "../../src/biquad.c" "../../src/ring_buffer.c"
    INCLUDE_DIRS "../../src"
    REQUIRES driver esp_adc)
