# p7newprobe

A Nirqoba project.

## Layout

- `src/main.nrqba` - entry point; `main` receives the command-line arguments.
- `lib/greeting.nrqba` - a module imported by the entry point.

## Build and run

```text
nirqoba run src/main.nrqba --module-path lib
nirqoba run src/main.nrqba --module-path lib -- one two
nirqoba build src/main.nrqba --module-path lib -o app.exe
```
