#include <lauxlib.h>
#include <lua.h>
#include <raylib.h>
#include <string.h>

#include "audio_system.h"
#include "character.h"

static bool font_tex_configured = false;

static void configure_default_font_texture(void) {
  if (font_tex_configured)
    return;
  Font font = GetFontDefault();
  if (font.texture.id == 0)
    return;
  SetTextureWrap(font.texture, TEXTURE_WRAP_CLAMP);
  SetTextureFilter(font.texture, TEXTURE_FILTER_POINT);
  font_tex_configured = true;
}

static int utf8_len(const char *s) {
  if (!s)
    return 0;
  int i = 0, n = 0, size = 0;
  while (s[i] != '\0') {
    GetCodepointNext(&s[i], &size);
    i += size;
    n++;
  }
  return n;
}

static int utf8_byte_index(const char *s, int cps) {
  if (!s)
    return 0;
  int i = 0, n = 0, size = 0;
  while (s[i] != '\0' && n < cps) {
    GetCodepointNext(&s[i], &size);
    i += size;
    n++;
  }
  return i; // byte offset after cps of symbols
}

char *TextWordWrap(const char *text, float maxWidth, Font font, float fontSize,
                   float spacing) {
  if (text == NULL)
    return NULL;

  int length = strlen(text);
  // allocate memory for new string with capacity for '\n'
  char *result = (char *)malloc(length * 2 + 1);
  if (result == NULL)
    return NULL;
  result[0] = '\0';

  int rIdx = 0;                // index in result string
  int lineStartIdx = 0;        // index of start of current line in result
  int lastSpaceSrcIdx = -1;    // index of last space in source
  int lastSpaceResultIdx = -1; // index of last space in result

  int i = 0;
  while (text[i] != '\0') {
    int bytesProcessed = 0;
    int codepoint = GetCodepointNext(&text[i], &bytesProcessed);

    if (codepoint == '\n') {
      result[rIdx++] = '\n';
      result[rIdx] = '\0';
      lineStartIdx = rIdx;
      lastSpaceSrcIdx = -1;
      lastSpaceResultIdx = -1;
      i += bytesProcessed;
      continue;
    }

    // skip leading spaces on a new line
    if (codepoint == ' ' && rIdx == lineStartIdx) {
      i += bytesProcessed;
      continue;
    }

    if (codepoint == ' ') {
      lastSpaceSrcIdx = i;
      lastSpaceResultIdx = rIdx;
    }

    // copy symbol
    for (int b = 0; b < bytesProcessed; b++) {
      result[rIdx++] = text[i + b];
    }
    result[rIdx] = '\0';

    Vector2 size =
        MeasureTextEx(font, &result[lineStartIdx], fontSize, spacing);

    if (size.x > maxWidth && rIdx - bytesProcessed > lineStartIdx) {
      if (lastSpaceResultIdx >= lineStartIdx) {
        // wrap at last space and reprocess remainder on the new line
        result[lastSpaceResultIdx] = '\n';
        rIdx = lastSpaceResultIdx + 1;
        i = lastSpaceSrcIdx + 1;
        lineStartIdx = rIdx;
        lastSpaceSrcIdx = -1;
        lastSpaceResultIdx = -1;
        result[rIdx] = '\0';
        continue;
      } else {
        // no space on this line: force break before current symbol
        rIdx -= bytesProcessed;
        result[rIdx++] = '\n';
        lineStartIdx = rIdx;
        lastSpaceSrcIdx = -1;
        lastSpaceResultIdx = -1;
        for (int b = 0; b < bytesProcessed; b++) {
          result[rIdx++] = text[i + b];
        }
        result[rIdx] = '\0';
      }
    }

    i += bytesProcessed;
  }

  return result;
}

// ---------------------------------------------------------------
// rvsn engine state (scene)
// ---------------------------------------------------------------
static struct {
  Texture2D bg;
  bool has_bg;

  Texture2D text_box;
  bool has_text_box;

  Font font;
  bool has_font;
} S;

static Font get_ui_font(void) { return S.has_font ? S.font : GetFontDefault(); }

// ---------------------------------------------------------------
// TV overscan (safe area) compensation
// framebuffer is treated as the design space (1280x720);
// ui content is mapped into a smaller centered safe rectangle
// like tiny3d_UserViewport() did in cookie clicker
// (scale 1280/916 and 720/582 -> margins ~47px/~43px on a TV)
// background stays full-bleed
// ---------------------------------------------------------------
#define SAFE_W 0.927f
#define SAFE_H 0.881f

static float safe_ox(void) { return GetScreenWidth() * (1.0f - SAFE_W) * 0.5f; }
static float safe_oy(void) {
  return GetScreenHeight() * (1.0f - SAFE_H) * 0.5f;
}
static float safe_sw(void) { return GetScreenWidth() * SAFE_W; }
static float safe_sh(void) { return GetScreenHeight() * SAFE_H; }
// ---------------------------------------------------------------
// Lua bindings
// ---------------------------------------------------------------

// rvsn.InitWindow(title)
static int l_InitWindow(lua_State *L) {
  const char *title = luaL_checkstring(L, 1);
  InitWindow(0, 0, title);
  return 0;
}

// rvsn.IsGamepadButtonPressed(gamepad,button)
static int l_IsPressedGamepadButton(lua_State *L) {
  int gamepad = luaL_checkinteger(L, 1);
  GamepadButton button = luaL_checkinteger(L, 2);

  bool is_pressed = IsGamepadButtonPressed(gamepad, button);

  lua_pushboolean(L, is_pressed);
  return 1;
}

// rvsn.SetBackground(path)
static int l_SetBackground(lua_State *L) {
  const char *path = luaL_checkstring(L, 1);
  Texture2D t = LoadTexture(path);
  if (t.id == 0 || t.width <= 0 || t.height <= 0) {
    TraceLog(LOG_WARNING, "cant load background: %s", path);
    return 0;
  }
  SetTextureWrap(t, TEXTURE_WRAP_CLAMP);
  if (S.has_bg)
    UnloadTexture(S.bg);
  S.bg = t;
  S.has_bg = 1;
  return 0;
}

// rvsn.ClearBackgroundScene() -- hide current background
static int l_ClearScene(lua_State *L) {
  if (S.has_bg) {
    UnloadTexture(S.bg);
    S.bg = (Texture2D){0};
  }
  S.has_bg = 0;
  return 0;
}

// rvsn.DrawText(text, x, y, fontSize, r, g, b, a)
static int l_DrawText(lua_State *L) {
  const char *text = luaL_checkstring(L, 1);
  int x = luaL_checkint(L, 2);
  int y = luaL_checkint(L, 3);
  int fontSize = luaL_checkint(L, 4);
  Color c = {luaL_checkint(L, 5), luaL_checkint(L, 6), luaL_checkint(L, 7),
             luaL_optint(L, 8, 255)};
  int size = (int)(fontSize * SAFE_H);
  if (!S.has_font)
    size = (int)(size / 10.0f + 0.5f) * 10;
  if (size < 8)
    size = 8;
  DrawTextEx(get_ui_font(), text,
             (Vector2){safe_ox() + x * SAFE_W, safe_oy() + y * SAFE_H}, size,
             size / 10.0f, c);
  return 0;
}

// rvsn.SetTextBox(path_to_file) -- show text box from file
static int l_ShowTextBox(lua_State *L) {
  const char *path_to_file = luaL_checkstring(L, 1);
  Texture2D t = LoadTexture(path_to_file);
  if (t.id == 0 || t.width <= 0 || t.height <= 0) {
    TraceLog(LOG_WARNING, "cant load textbox: %s", path_to_file);
    return 0;
  }
  SetTextureWrap(t, TEXTURE_WRAP_CLAMP);
  if (S.has_text_box)
    UnloadTexture(S.text_box);
  S.text_box = t;
  S.has_text_box = true;
  return 0;
}
// rvsn.HideTextBox() --hide text box
static int l_HideTextBox(lua_State *L) {
  if (S.has_text_box) {
    UnloadTexture(S.text_box);
    S.text_box = (Texture2D){0};
  }
  S.has_text_box = 0;
  return 0;
}

// rvsn.SetFont(path, size) -- load TTF/OTF font (ASCII)
static int l_SetFont(lua_State *L) {
  const char *path = luaL_checkstring(L, 1);
  int size = luaL_optint(L, 2, 40);
  if (size < 8)
    size = 8;

  Font f = LoadFontEx(path, size, NULL, 0);
  if (f.texture.id == 0 || f.glyphCount == 0) {
    TraceLog(LOG_WARNING, "cant load font: %s", path);
    return 0;
  }
  SetTextureWrap(f.texture, TEXTURE_WRAP_CLAMP);
  SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);

  if (S.has_font)
    UnloadFont(S.font);
  S.font = f;
  S.has_font = true;
  return 0;
}

// rvsn.ClearFont() -- back to the built-in default font
static int l_ClearFont(lua_State *L) {
  if (S.has_font) {
    UnloadFont(S.font);
    S.font = (Font){0};
  }
  S.has_font = false;
  return 0;
}

static int l_SetCharacterPosition(lua_State *L) {
  int id = luaL_checkint(L, 1);
  if (id < 0 || id >= MAX_CHARACTERS || !chars[id]) {
    return luaL_error(L, "invalid character id: %d", id);
  }

  const char *position = luaL_checkstring(L, 2);

  if (strcmp(position, "left") == 0) {
    chars[id]->character_position = LEFT;
  } else if (strcmp(position, "center") == 0) {
    chars[id]->character_position = CENTER;
  } else if (strcmp(position, "right") == 0) {
    chars[id]->character_position = RIGHT;
  }
  return 0;
}

// rvsn.SetCharacterSprite
static int l_SetCharacterSprite(lua_State *L) {
  int id = luaL_checkint(L, 1);

  if (id < 0 || id >= MAX_CHARACTERS || !chars[id]) {
    return luaL_error(L, "invalid character id: %d", id);
  }
  const char *path_to_file = luaL_checkstring(L, 2);
  int scale = luaL_checkint(L, 3);
  const char *position = luaL_checkstring(L, 4);

  if (strcmp(position, "left") == 0) {
    chars[id]->character_position = LEFT;
  } else if (strcmp(position, "center") == 0) {
    chars[id]->character_position = CENTER;
  } else if (strcmp(position, "right") == 0) {
    chars[id]->character_position = RIGHT;
  }

  Texture2D t = LoadTexture(path_to_file);
  if (t.id == 0 || t.width <= 0 || t.height <= 0) {
    TraceLog(LOG_WARNING, "cant load character sprite: %s", path_to_file);
    return 0;
  }

  if (chars[id]->has_sprite)
    UnloadTexture(chars[id]->sprite);
  SetTextureWrap(t, TEXTURE_WRAP_CLAMP);
  chars[id]->sprite = t;
  SetTextureFilter(chars[id]->sprite, TEXTURE_FILTER_BILINEAR);
  chars[id]->sprite_scale = scale;
  chars[id]->has_sprite = true;

  return 0;
}

// rvsn.HideCharacterSprite
static int l_HideCharacterSprite(lua_State *L) {
  int id = luaL_checkint(L, 1);
  if (id < 0 || id >= MAX_CHARACTERS || !chars[id]) {
    return luaL_error(L, "invalid character id: %d", id);
  }
  if (chars[id]->has_sprite) {
    UnloadTexture(chars[id]->sprite);
    chars[id]->has_sprite = false;
  }
  return 0;
}

static int l_DrawCharacter(lua_State *L) {
  int id = luaL_checkint(L, 1);
  if (id < 0 || id >= MAX_CHARACTERS || !chars[id]) {
    return luaL_error(L, "invalid character id: %d", id);
  }
  int scale_in_percents = luaL_checkint(L, 2);
  const char *pos = luaL_checkstring(L, 3);
  int alpha = luaL_optint(L, 4, 255);

  if (chars[id] == NULL || !chars[id]->has_sprite ||
      chars[id]->sprite.width <= 0 || chars[id]->sprite.height <= 0)
    return 0;

  float scale = (float)scale_in_percents / 100.0f;

  float res_scale = scale * (GetScreenHeight() / 720.0f);

  float w = chars[id]->sprite.width * res_scale;
  float h = chars[id]->sprite.height * res_scale;

  float posX = safe_ox() + (safe_sw() - w) / 2.0f;

  switch (chars[id]->character_position) {
  case CENTER:
    posX = safe_ox() + (safe_sw() - w) / 2.0f;
    break;
  case RIGHT:
    posX = safe_ox() + safe_sw() * 0.9f - w;
    break;
  case LEFT:
    posX = safe_ox() + safe_sw() * 0.1f;
    break;
  }

  float posY = GetScreenHeight() - h;

  DrawTextureEx(chars[id]->sprite, (Vector2){posX, posY}, 0.0f, res_scale,
                (Color){255, 255, 255, alpha});
  return 0;
}

static int l_GetScreenWidth(lua_State *L) {
  lua_pushnumber(L, GetScreenWidth());
  return 1;
}

static int l_GetScreenHeight(lua_State *L) {
  lua_pushnumber(L, GetScreenHeight());
  return 1;
}

// ---------------------------------------------------------------
// enum GamepadButton as constants rvsn.* for Lua
// ---------------------------------------------------------------
static void lua_register_gamepad_buttons(lua_State *L) {
  // rvsn.GAMEPAD_BUTTON_*
  lua_pushinteger(L, 0);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_UNKNOWN"); // 0  Unknown button

  lua_pushinteger(L, 1);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_LEFT_FACE_UP"); // 1  DPAD up
  lua_pushinteger(L, 2);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_LEFT_FACE_DOWN"); // 2  DPAD down
  lua_pushinteger(L, 3);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_LEFT_FACE_LEFT"); // 3  DPAD left
  lua_pushinteger(L, 4);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_LEFT_FACE_RIGHT"); // 4 DPAD right

  lua_pushinteger(L, 5);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_RIGHT_FACE_DOWN"); // 5 Cross / A
  lua_pushinteger(L, 6);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_RIGHT_FACE_RIGHT"); // 6 Circle / B
  lua_pushinteger(L, 7);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_RIGHT_FACE_LEFT"); // 7 Square / X
  lua_pushinteger(L, 8);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_RIGHT_FACE_UP"); // 8 Triangle / Y

  lua_pushinteger(L, 9);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_LEFT_TRIGGER_1"); // 9  L1 shoulder
  lua_pushinteger(L, 10);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_LEFT_TRIGGER_2"); // 10 L2 trigger
  lua_pushinteger(L, 11);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_RIGHT_TRIGGER_1"); // 11 R1 shoulder
  lua_pushinteger(L, 12);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_RIGHT_TRIGGER_2"); // 12 R2 trigger

  lua_pushinteger(L, 13);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_MIDDLE_LEFT"); // 13 Select
  lua_pushinteger(L, 14);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_MIDDLE"); // 14 PS / home
  lua_pushinteger(L, 15);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_MIDDLE_RIGHT"); // 15 Start

  lua_pushinteger(L, 16);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_LEFT_THUMB"); // 16 L3
  lua_pushinteger(L, 17);
  lua_setfield(L, -2, "GAMEPAD_BUTTON_RIGHT_THUMB"); // 17 R3
}

static const luaL_Reg rvsn_funcs[] = {
    // Basic raylib
    {"InitWindow", l_InitWindow},
    {"DrawText", l_DrawText},
    {"GetScreenHeight", l_GetScreenHeight},
    {"GetScreenWidth", l_GetScreenWidth},

    // Background
    {"SetBackground", l_SetBackground},
    {"ClearBackground", l_ClearScene},

    // TextBox
    {"SetTextBox", l_ShowTextBox},
    {"ClearTextBox", l_HideTextBox},

    // Font
    {"SetFont", l_SetFont},
    {"ClearFont", l_ClearFont},

    // Gamepad
    {"IsGamepadButtonPressed", l_IsPressedGamepadButton},

    // Character
    {"InitCharacter", l_InitCharacter},
    {"SetCharacterSprite", l_SetCharacterSprite},
    {"SetCharacterPosition", l_SetCharacterPosition},
    {"HideCharacterSprite", l_HideCharacterSprite},
    {"DrawCharacter", l_DrawCharacter},
    {"CharacterSay", l_CharacterSay},
    {"SkipText", l_SkipText},
    {"SetTextSpeed", l_SetTextSpeed},
    {"IsTextComplete", l_IsTextComplete},

    // AUDIO
    {"PlayAudioFile", l_PlayAudioFile},
    {"SetBackgroundMusic", l_SetBackgroundMusic},
    {"StopSound", l_StopSound},
    {"StopBackgroundMusic", l_StopBackgroundMusic},
    {"PauseBackgroundMusic", l_PauseBackgroundMusic},
    {"UnpauseBackgroundMusic", l_UnpauseBackgroundMusic},

    {NULL, NULL}};

int luaopen_rvsn(lua_State *L) {
  luaL_register(L, "rvsn", rvsn_funcs);
  lua_register_gamepad_buttons(L); // constants rvsn.GAMEPAD_BUTTON_*
  return 1;
}

// ---------------------------------------------------------------
// C-side rendering, called from main loop BEFORE Lua's on_draw
// ---------------------------------------------------------------

void rvsn_draw_background(void) {
  // BACKGROUND DRAWING
  if (!S.has_bg || S.bg.id == 0 || S.bg.width <= 0 || S.bg.height <= 0) {
    TraceLog(LOG_WARNING, "warning: cant load background");
    return;
  }
  Texture2D *bg = &S.bg;
  Rectangle src = {0, 0, (float)bg->width, (float)bg->height};
  Rectangle dst = {0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()};
  DrawTexturePro(*bg, src, dst, (Vector2){0, 0}, 0.0f, WHITE);
}

void rvsn_draw_ui(void) {
  configure_default_font_texture();

  // TEXT BOX DRAWING
  if (!S.has_text_box) {
    TraceLog(LOG_WARNING, "warning: cant load textbox");
  } else {

    Texture2D *text_box = &S.text_box;
    float screenW = safe_sw();
    float screenH = safe_sh();

    // proportions of source texture
    float aspect = (float)text_box->height / (float)text_box->width;

    float dstW = screenW * 0.9f; // 90% screen width
    float dstH = dstW * aspect;  // height by proportions

    // limitation: box != 1/3 screen
    float maxH = screenH / 3.0f;
    if (dstH > maxH) {
      dstH = maxH;
      dstW = dstH / aspect; // if enter to limit — splush width
    }

    float x = safe_ox() + (screenW - dstW) / 2.0f; // center
    float y = safe_oy() + screenH - dstH;          // locked to down

    DrawTexturePro(
        *text_box,
        (Rectangle){0, 0, (float)text_box->width, (float)text_box->height},
        (Rectangle){x, y, dstW, dstH}, (Vector2){0, 0}, 0.0f, WHITE);

    // TEXT
    float margin = dstH * 0.04f;
    float innerX = x + margin;           // left border of text
    float innerW = dstW - margin * 2.0f; // available width of line
    float cursorY = y + margin;          // write from up to down

    Font fnt = get_ui_font();

    int font_base = fnt.baseSize;
    if (font_base < 1)
      font_base = 10;

    float res_scale = safe_sh() / 720.0f;
    int txt_size = (int)(32 * res_scale);
    int name_size = (int)(22 * res_scale);

    if (!S.has_font) {
      txt_size = (int)(txt_size / (float)font_base + 0.5f) * font_base;
      name_size = (int)(name_size / (float)font_base + 0.5f) * font_base;
      if (txt_size < font_base)
        txt_size = font_base;
      if (name_size < font_base)
        name_size = font_base;
    }
    if (txt_size < 8)
      txt_size = 8;
    if (name_size < 8)
      name_size = 8;

    float spacing = 1.0f;

    if (say_text != NULL && say_name[0] != '\0') {
      DrawTextEx(fnt, say_name, (Vector2){innerX, cursorY}, name_size, spacing,
                 say_name_color);

      // move cursor Y down after name
      cursorY += (int)(name_size * 1.4f);
    }

    char *wrappedText = TextWordWrap(say_text, innerW, fnt, txt_size, spacing);
    if (wrappedText == NULL)
      return;
    int total = utf8_len(wrappedText);
    int visible = total;
    if (!say_skip && say_cps > 0.0f) {
      visible = (int)((GetTime() - say_start) * say_cps);
      if (visible > total)
        visible = total;
    }
    say_done = (visible >= total);
    int bytes = utf8_byte_index(wrappedText, visible);
    char *shown = malloc(bytes + 1);
    if (shown != NULL) {
      memcpy(shown, wrappedText, bytes);
      shown[bytes] = '\0';

      // draw line by line: a multi-line DrawTextEx corrupts on real RSX
      float ly = cursorY;
      char *line = shown;
      while (line != NULL && *line != '\0') {
        char *nl = strchr(line, '\n');
        if (nl != NULL)
          *nl = '\0';
        DrawTextEx(fnt, line, (Vector2){innerX, ly}, txt_size, spacing, WHITE);
        if (nl == NULL)
          break;
        *nl = '\n';
        line = nl + 1;
        ly += (float)txt_size + 2.0f;
      }
      free(shown);
    }
    free(wrappedText);
  }
}
