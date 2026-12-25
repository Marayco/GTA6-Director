# Security

Director loads a DLL into the running game, opens film files that other people may have made, and takes commands through a named pipe that only your own Windows account and administrators can use. If you find a way to misuse one of these, please [report it in private](https://github.com/Marayco/GTA6-Director/security/advisories/new) and not in an issue.

Examples of what to report:

- A film or picture file that crashes Director in a way that could run code
- Another account on the PC, or a website, that can send commands to Director
- A download here that is not the one I made. Each zip has its SHA-256 beside it

These are known and need no report: antivirus warnings about the unsigned DLL, and commands from your own account that read or write the game's memory.

I fix problems in the newest version only.
