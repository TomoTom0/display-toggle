# CLI Usage

display_toggle.exe - Display configuration profile manager (CLI)

## Commands

```
display_toggle.exe <command> [args]
```

### list

Show active displays with friendly name, GDI device name, and resolution.

```
display_toggle.exe list
```

### profiles

List saved profiles with display count.

```
display_toggle.exe profiles
```

### save \<name\>

Save current display configuration as a profile.

```
display_toggle.exe save my_setup
```

### load \<name\>

Load and apply a saved profile.

```
display_toggle.exe load my_setup
```

### primary \<target\>

Make a display the primary (main) display, by partial match of Friendly
Name. The whole layout shifts so the target sits at (0,0); relative
positions are unchanged. Ambiguous matches fail like `disable`, and an
already-primary target is a no-op success.

```
display_toggle.exe primary VG270
```

### disable \<target\>

Disable a display by partial match of Friendly Name. If the partial match
hits more than one active display, the command fails instead of picking
one. Disabling the only active display is refused. An empty target is
rejected.

Profile names must not contain path separators or `:` `*` `?` `"` `<` `>`
`|`, must not end with a dot or space, and must not be a Windows reserved
device name (CON, NUL, COM1, ...). A name is never treated as a file path.
See the root README for exit codes and troubleshooting.

```
display_toggle.exe disable LG
display_toggle.exe disable VG270
```

### generate

Generate launcher exe for each profile in bin/individual/.

```
display_toggle.exe generate
```
