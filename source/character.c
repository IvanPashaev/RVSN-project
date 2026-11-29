#include "character.h"
#include "lauxlib.h"
#include "lua.h"
#include "raylib.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

char say_name[64];
char say_text[1024];
double say_start;
float say_cps = 40.0f;
bool say_skip = false;
bool say_done = true;
Color say_name_color;

TextBuffer TextBoxTextBuffer = {0};

Character *chars[MAX_CHARACTERS];

Character *InitCharacter(const char *name, Color color) {
  Character *c = calloc(1, sizeof(Character));
  if (!c)
    return NULL;
  size_t n = strlen(name) + 1;
  c->name = malloc(n);
  if (!c->name) {
    free(c);
    return NULL;
  }
  memcpy(c->name, name, n);
  c->color = color;
  return c;
}

int l_InitCharacter(lua_State *L) {
  int id = luaL_checkint(L, 1);
  if (id < 0 || id >= MAX_CHARACTERS) {
    return luaL_error(L, "invalid character id: %d", id);
  }
  const char *name = luaL_checkstring(L, 2);
  Color color = {luaL_checkint(L, 3), luaL_checkint(L, 4), luaL_checkint(L, 5),
                 luaL_checkint(L, 6)};

  chars[id] = InitCharacter(name, color);
  return 0;
}

int l_CharacterSay(lua_State *L) {
  int id = luaL_checkint(L, 1);
  if (id < 0 || id >= MAX_CHARACTERS || !chars[id]) {
    return luaL_error(L, "invalid character id: %d", id);
  }
  const char *text = luaL_checkstring(L, 2);

  snprintf(say_text, sizeof(say_text), "%s", text);
  snprintf(say_name, sizeof(say_name), "%s", chars[id]->name);
  say_name_color = chars[id]->color;

  say_start = GetTime();
  say_skip = false;
  say_done = false;
  return 0;
}

int l_SetTextSpeed(lua_State *L) {
  say_cps = luaL_checknumber(L, 1);
  return 0;
}
int l_SkipText(lua_State *L) {
  say_skip = true;
  return 0;
}
int l_IsTextComplete(lua_State *L) {
  lua_pushboolean(L, say_done);
  return 1;
}
