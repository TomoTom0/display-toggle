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

### disable \<target\>

Disable a display by partial match of Friendly Name.

```
display_toggle.exe disable LG
display_toggle.exe disable VG270
```

### generate

Generate launcher exe for each profile in bin/individual/.

```
display_toggle.exe generate
```
