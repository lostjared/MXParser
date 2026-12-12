// Imported declarations are supplied by --imports.
int *allocate_values(void) {
    return cstd_malloc(3 * sizeof(int));
}

int script_value = 6;

int test_eval(void) {
    char *output = cstd_eval("int scale(int value) { return value * 7; }");
    if (!output || output[0])
        return 0;
    cstd_free(output);

    output = cstd_eval("script_value = scale(script_value);");
    if (!output || output[0] || script_value != 42)
        return 0;
    cstd_free(output);

    output = cstd_eval("script_value + cstd_abs(-1)");
    if (!output || cstd_strcmp(output, "43") != 0)
        return 0;
    cstd_free(output);

    output = cstd_eval("{ cstd_puts(\"keep  spacing\"); cstd_putchar('X'); cstd_printf(\"%d\", script_value); printf(\"!\"); }");
    if (!output || cstd_strcmp(output, "keep  spacing\nX42!") != 0)
        return 0;
    cstd_free(output);

    output = cstd_eval("int broken =");
    if (!output || cstd_strncmp(output, "Error: ", 7) != 0)
        return 0;
    cstd_free(output);
    output = cstd_eval("script_value");
    int ok = output && cstd_strcmp(output, "42") == 0;
    cstd_free(output);
    return ok;
}

int main(void) {
    if (cstd_abs(-42) != 42 || cstd_sqrt(81.0) != 9.0 ||
        cstd_pow(2.0, 5.0) != 32.0 || cstd_round(-2.5) != -3.0)
        return 1;
    if (cstd_isalpha('Z') != 1 || cstd_isdigit('Z') != 0 ||
        cstd_tolower('Z') != 'z' || cstd_toupper(-1) != -1)
        return 2;
    if (cstd_strlen("ls-C") != 4 || cstd_strcmp("abc", "abd") >= 0 ||
        cstd_strncmp("abc", "abd", 2) != 0 ||
        cstd_strchr_index("ababa", 'b') != 1 || cstd_strrchr_index("ababa", 'b') != 3 ||
        cstd_strstr_index("ls-C", "C") != 3 || cstd_strstr_index("ls-C", "x") != -1 ||
        cstd_strspn("123abc", "123") != 3 || cstd_strcspn("abc123", "123") != 3)
        return 3;
    if (cstd_strtoll("-2a!", 16) != -42 || cstd_strtoll("42", 1) != 0 ||
        cstd_strtoull("18446744073709551615", 10) != 18446744073709551615ULL ||
        cstd_strtod("2.5") != 2.5)
        return 4;
    if (cstd_puts("cstd CLI") < 0 || cstd_flush_stdout() != 0 || cstd_time() < 0)
        return 5;

    cstd_remove("renamed.dat");
    if (cstd_fopen("sample.dat", "invalid") != 0)
        return 6;
    unsigned long long file = cstd_fopen("sample.dat", "w+b");
    if (file == 0 || cstd_fputs("C", file) < 0 || cstd_fputc(255, file) != 255 ||
        cstd_ftell(file) != 2 || cstd_fseek(file, 0, 0) != 0)
        return 7;
    if (cstd_fgetc(file) != 'C' || cstd_fgetc(file) != 255 ||
        cstd_fgetc(file) != -1 || cstd_feof(file) != 1 || cstd_ferror(file) != 0)
        return 8;
    if (cstd_fseek(file, 0, 0) != 0 || cstd_feof(file) != 0 ||
        cstd_fclose(file) != 0 || cstd_fclose(file) != -1 ||
        cstd_fgetc(file) != -1)
        return 9;
    if (cstd_rename("sample.dat", "renamed.dat") != 0)
        return 10;
    unsigned long long reopened = cstd_fopen("renamed.dat", "rb");
    if (reopened == 0 || reopened == file || cstd_fgetc(reopened) != 'C' ||
        cstd_fclose(reopened) != 0 || cstd_remove("renamed.dat") != 0)
        return 11;

    if (cstd_regex_match("AB-42", "(?i)[a-z]+-\\d+") != 1 ||
        cstd_regex_match("xx AB-42", "(?i)[a-z]+-\\d+") != 0 ||
        cstd_regex_match("ab", "a|ab") != 1 ||
        cstd_regex_match("ab\n", "ab$") != 0 ||
        cstd_regex_match("book", "bo+?k") != 1 ||
        cstd_regex_match("go-go", "(\\w+)-\\1") != 1 ||
        cstd_regex_match("", "") != 1 || cstd_regex_match("abc", "(") != -1)
        return 12;
    if (cstd_regex_search("a:12", "(?<=:)\\d+(?!\\w)") != 2 ||
        cstd_regex_search("ab\nCD", "(?m)^[A-Z]+$") != 3 ||
        cstd_regex_search("ERROR", "^[A-Z]+$") != 0 ||
        cstd_regex_search("abc", "z") != -1 || cstd_regex_search("abc", "[") != -2)
        return 13;

    const char *text = "a=42 b=";
    const char *pattern = "(?<key>[a-z])=(?<value>\\d*)(!)?";
    long long capture = cstd_regex_capture(text, pattern, 0);
    int key = cstd_regex_group_index(capture, "key");
    int value = cstd_regex_group_index(capture, "value");
    if (capture <= 0 || cstd_regex_group_count(capture) != 3 || key != 1 || value != 2 ||
        cstd_regex_group_start(capture, 0) != 0 || cstd_regex_group_length(capture, 0) != 4 ||
        cstd_regex_group_start(capture, key) != 0 ||
        cstd_regex_group_start(capture, value) != 2 || cstd_regex_group_length(capture, value) != 2 ||
        cstd_regex_group_start(capture, 3) != -1 || cstd_regex_group_length(capture, 3) != -1 ||
        cstd_regex_group_index(capture, "missing") != -1)
        return 14;

    long long next = cstd_regex_capture(text, pattern, 4);
    if (next <= 0 || next == capture || cstd_regex_group_start(next, 0) != 5 ||
        text[cstd_regex_group_start(next, key)] != 'b' ||
        cstd_regex_group_start(next, value) != 7 || cstd_regex_group_length(next, value) != 0 ||
        cstd_regex_group_start(next, 4) != -1 || cstd_regex_group_length(next, -1) != -1 ||
        cstd_regex_group_start(capture, value) != 2)
        return 15;
    if (cstd_regex_close(capture) != 0 || cstd_regex_close(capture) != -1 ||
        cstd_regex_group_count(capture) != -1 || cstd_regex_group_start(capture, 0) != -1 ||
        cstd_regex_close(next) != 0 || cstd_regex_capture(text, pattern, 7) != 0 ||
        cstd_regex_capture(text, pattern, 8) != -1 || cstd_regex_capture(text, pattern, -1) != -1 ||
        cstd_regex_capture(text, "(", 0) != -1)
        return 16;

    long long utf = cstd_regex_capture("é Ω", "(*UTF)(*UCP)(\\p{Greek}+)", 2);
    if (utf <= 0 || cstd_regex_group_start(utf, 1) != 3 ||
        cstd_regex_group_length(utf, 1) != 2 || cstd_regex_close(utf) != 0 ||
        cstd_regex_capture("é", "(*UTF).", 1) != -1)
        return 17;
    long long duplicate = cstd_regex_capture("b", "(?J)(?<letter>a)|(?<letter>b)", 0);
    if (duplicate <= 0 || cstd_regex_group_index(duplicate, "letter") != 2 ||
        cstd_regex_group_start(duplicate, 1) != -1 || cstd_regex_close(duplicate) != 0)
        return 18;

    int *values = allocate_values();
    char *buffer = cstd_calloc(3, sizeof(char));
    if (!values || !buffer || buffer[0] != 0 || buffer[2] != 0)
        return 19;
    values[0] = 12;
    values[2] = 30;
    buffer[0] = 'o';
    buffer[1] = 'k';
    if (*(values + 2) + values[0] != 42 || cstd_strcmp(buffer, "ok") != 0)
        return 20;

    struct Entry {
        char label[4];
        double amount;
        int *pointer;
    };
    struct Entry original = {{'a', 'b', 0, 0}, 2.5, values};
    struct Entry copy = {{0}, 0.0, 0};
    struct Entry *entries = cstd_calloc(2, sizeof(struct Entry));
    if (!entries || entries[0].amount != 0.0 || entries[1].pointer != 0)
        return 21;
    entries[1] = original;
    copy = entries[1];
    if (copy.pointer != values || copy.amount != 2.5 || cstd_strcmp(copy.label, "ab") != 0)
        return 22;
    entries[1] = entries[0];
    if (entries[1].label[1] != 0 || entries[1].amount != 0.0 || entries[1].pointer != 0)
        return 23;
    cstd_free(entries);
    cstd_free(buffer);
    cstd_free(values);
    cstd_free(0);
    if (cstd_malloc(0) != 0 || cstd_calloc(0, 3) != 0 || cstd_calloc(4, 0) != 0 ||
        cstd_malloc(18446744073709551615UL) != 0 || cstd_calloc(9223372036854775809UL, 2) != 0)
        return 24;

    char formatted[32];
    if (cstd_printf("formatted %s %d\n", "output", 42) != 20 ||
        cstd_sprintf(formatted, "%04d %.1f %s", 42, 2.5, "ok") != 11 ||
        cstd_strcmp(formatted, "0042 2.5 ok") != 0 ||
        cstd_snprintf(formatted, 4, "%s", "abcde") != 5 ||
        cstd_strcmp(formatted, "abc") != 0 || cstd_snprintf(0, 0, "%d", 42) != 2)
        return 25;

    int parsed = 0, consumed = 0;
    unsigned short parsed_hex = 0;
    double fraction = 0.0;
    if (cstd_sscanf("skip -42,0x10 2.5 END!", "%*s %d,%hx %lf %3[A-Z]%n",
                    &parsed, &parsed_hex, &fraction, formatted, &consumed) != 4 ||
        parsed != -42 || parsed_hex != 16 || fraction != 2.5 || consumed != 21 ||
        cstd_strcmp(formatted, "END") != 0 ||
        cstd_sscanf("", "%d", &parsed) != -1 ||
        cstd_sscanf("wrong", "%d", &parsed) != 0 || parsed != -42 ||
        cstd_sscanf("3", "%*d%d", &parsed) != -1 ||
        cstd_sscanf("  %42", "%%%d", &parsed) != 1 || parsed != 42)
        return 26;
    formatted[2] = '!';
    if (cstd_sscanf(" a", "%2c", formatted) != 1 ||
        formatted[0] != ' ' || formatted[1] != 'a' || formatted[2] != '!' ||
        cstd_sscanf("0x2a", "%i", &parsed) != 1 || parsed != 42)
        return 27;

    unsigned long long formatted_file = cstd_fopen("formatted.dat", "w+b");
    char *line = cstd_malloc(32);
    if (!formatted_file || !line ||
        cstd_fprintf(formatted_file, "%d %s\nrest", 42, "tail") != 12 ||
        cstd_fflush(formatted_file) != 0 || cstd_fseek(formatted_file, 0, 0) != 0)
        return 28;
    if (cstd_fscanf(formatted_file, "%d", &parsed) != 1 || parsed != 42 ||
        cstd_fgets(line, 32, formatted_file) != line || cstd_strcmp(line, " tail\n") != 0 ||
        cstd_fgets(line, 3, formatted_file) != line || cstd_strcmp(line, "re") != 0 ||
        cstd_fgets(line, 32, formatted_file) != line || cstd_strcmp(line, "st") != 0 ||
        cstd_fgets(line, 32, formatted_file) != 0 || cstd_strcmp(line, "st") != 0 ||
        cstd_fclose(formatted_file) != 0 || cstd_fgets(line, 32, formatted_file) != 0 ||
        cstd_remove("formatted.dat") != 0)
        return 29;
    cstd_free(line);

    unsigned long long binary = cstd_fopen("block.dat", "w+b");
    const unsigned char source[3] = {255, 0, 'Z'};
    unsigned char destination[4] = {1, 1, 1, 1};
    if (!binary || cstd_fwrite(source, 1, sizeof(source), binary) != 3 ||
        cstd_fseek(binary, 0, 0) != 0 ||
        cstd_fread(destination, 2, 2, binary) != 1 || cstd_feof(binary) != 1 ||
        destination[0] != 255 || destination[1] != 0 || destination[2] != 'Z' || destination[3] != 1 ||
        cstd_fread(0, 0, 1, binary) != 0 || cstd_fclose(binary) != 0 ||
        cstd_fread(destination, 1, 1, binary) != 0 || cstd_fwrite(source, 1, 1, binary) != 0 ||
        cstd_remove("block.dat") != 0)
        return 30;
    if (cstd_fclose(stdin) != -1 || cstd_fclose(stdout) != -1 || cstd_fclose(stderr) != -1 ||
        cstd_fprintf(stdout, "%s\n", "stdout") != 7 || cstd_fprintf(stderr, "%s\n", "stderr") != 7)
        return 31;

    const char *path = "whole-file.txt";
    cstd_remove(path);
    if (cstd_readfile(path) != 0 ||
        cstd_writefile(path, "w", "first\n") != 0 ||
        cstd_writefile(path, "a", "second\n") != 0 ||
        cstd_writefile(path, "r", "ignored") != -1 ||
        cstd_writefile(path, "invalid", "ignored") != -1)
        return 32;
    const char *whole_text = cstd_readfile(path);
    if (!whole_text || cstd_strcmp(whole_text, "first\nsecond\n") != 0 ||
        cstd_writefile(path, "w", "") != 0)
        return 33;
    char *empty = cstd_readfile(path);
    if (!empty || empty[0] != 0 || cstd_strcmp(whole_text, "first\nsecond\n") != 0 ||
        cstd_remove(path) != 0)
        return 34;
    cstd_free(empty);
    cstd_free((void *)whole_text);
    if (sizeof(int8_t) != 1 || sizeof(uint8_t) != 1 ||
        sizeof(int16_t) != 2 || sizeof(uint16_t) != 2 ||
        sizeof(int32_t) != 4 || sizeof(uint32_t) != 4 ||
        sizeof(int64_t) != 8 || sizeof(uint64_t) != 8 ||
        (int8_t)-1 >= 0 || (uint8_t)-1 != 255 ||
        (int16_t)-1 >= 0 || (uint16_t)-1 != 65535 ||
        (int32_t)-1 >= 0 || (uint32_t)-1 != 4294967295U ||
        (int64_t)-1 >= 0 || (uint64_t)-1 != 18446744073709551615ULL)
        return 35;
    if (!test_eval())
        return 36;
    return 42;
}
