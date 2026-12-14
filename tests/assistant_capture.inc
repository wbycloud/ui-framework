static void capture_surface(ui_web_view_t *view, const wchar_t *folder, const wchar_t *name)
{
    ui_rect_t rect = {0};
    ui_pixel_buffer_t pixels = {0};
    pixels.size = sizeof(pixels);
    CHECK(ui_web_view_get_rect(view, &rect) == UI_STATUS_OK);
    CHECK(ui_web_view_capture_rgba(view, rect.width, rect.height, 96, &pixels) == UI_STATUS_OK);
    pixels.capacity = pixels.stride * pixels.height;
    pixels.pixels = malloc(pixels.capacity);
    CHECK(pixels.pixels != NULL);
    if (!pixels.pixels) return;
    CHECK(ui_web_view_capture_rgba(view, rect.width, rect.height, 96, &pixels) == UI_STATUS_OK);
    for (size_t i = 0; i < pixels.capacity; i += 4) {
        unsigned char red = pixels.pixels[i];
        pixels.pixels[i] = pixels.pixels[i + 2];
        pixels.pixels[i + 2] = red;
    }
    wchar_t path[4096];
    _snwprintf_s(path, 4096, _TRUNCATE, L"%s/%s.bmp", folder, name);
    FILE *file = _wfopen(path, L"wb");
    CHECK(file != NULL);
    if (file) {
        BITMAPFILEHEADER header = {0};
        BITMAPINFOHEADER image = {0};
        image.biSize = sizeof(image);
        image.biWidth = pixels.width;
        image.biHeight = -(LONG)pixels.height;
        image.biPlanes = 1;
        image.biBitCount = 32;
        header.bfType = 0x4d42;
        header.bfOffBits = sizeof(header) + sizeof(image);
        header.bfSize = header.bfOffBits + (DWORD)pixels.capacity;
        CHECK(fwrite(&header, sizeof(header), 1, file) == 1);
        CHECK(fwrite(&image, sizeof(image), 1, file) == 1);
        CHECK(fwrite(pixels.pixels, 1, pixels.capacity, file) == pixels.capacity);
        CHECK(fclose(file) == 0);
    }
    free(pixels.pixels);
}

static void capture_page(host_window_t *s,const wchar_t *folder,const wchar_t *name)
{
    capture_surface(s->view,folder,name);
}
