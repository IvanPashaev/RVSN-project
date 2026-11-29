# Class Character

basic class for characters.

## Character.new

**Syntax**
`local SyrianMan = Character.new(0,"SyrianClippy","/dev_hdd0/simple_test/images/syria.png",120,"center")`

**Parameters**
| Param | Type | Required | Desc |
| :--- | :--- | :--- | :--- |
| `id` | int | Yes | id in characters slots |
| `name` | string | Yes | name of character |
| `sprite_path` | string | No | path to sprite |
| `sprite_scale` | int | No | scale of sprite in percents |
| `position` | string | No | position where character will drawn(center or left or right) |

## Character:set_sprite

**Syntax**
`SyrianMan:set_sprite("/dev_hdd0/simple_test/images/syria.png",120)`

**Parameters**
| Param | Type | Required | Desc |
| :--- | :--- | :--- | :--- |
| `path` | int | Yes | id in characters slots |
| `scale` | string | Yes | scale of sprite |

## Character:set_position

**Syntax**
`SyrianMan:set_position("right")`

**Parameters**
| Param | Type | Required | Desc |
| :--- | :--- | :--- | :--- |
| `position` | string | Yes | position where character will drawn(center or left or right) |


## Character:fade_in

run tween spawn

**Syntax**
`SyrianMan:fade_in(300)`

**Parameters**
| Param | Type | Required | Desc |
| :--- | :--- | :--- | :--- |
| `speed` | int | Yes | speed of spawn |

## Character:fade_out

run tween despawn

**Syntax**
`SyrianMan:fade_out(300)`

**Parameters**
| Param | Type | Required | Desc |
| :--- | :--- | :--- | :--- |
| `speed` | int | Yes | speed of despawn |

## Character:update

call in on_update hook

**syntax**
`SyrianMan:update(60)`

**parameters**
| param | type | required | desc |
| :--- | :--- | :--- | :--- |
| `dt` | int | yes | delta time |

## Character:draw

call in on_draw hook

**syntax**
`syrianman:draw()`
