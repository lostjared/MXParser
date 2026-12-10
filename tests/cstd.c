// Imported declarations are supplied by --imports.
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
    return 42;
}
