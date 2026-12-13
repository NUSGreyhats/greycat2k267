# Speech engine provenance

`rsynth.h` is an unmodified copy of Mattias Gustavsson's `speech.h` v0.1:

- Repository: https://github.com/mattiasgustavsson/libs
- Commit: `bc03ac2268db88d1fadfbe4cee5ec1d55f715edc`
- Source: https://github.com/mattiasgustavsson/libs/blob/bc03ac2268db88d1fadfbe4cee5ec1d55f715edc/speech.h
- SHA-256: `9368a13b44b50bbcfd5ec10e82bf0472fafecc74f6c07740abfa702d7bd3f726`

Its complete upstream licence notice is retained at the end of the header.
The engine derives from the SoLoud speech engine and rsynth; the notice
describes public-domain origins and dedicates the changes to the public domain,
with CC0 as an alternative. No pronunciation dictionary or recorded clips are
included.

GreyCat's wrapper uses the internal 11,025 Hz mono synthesis path directly,
avoiding the public API's large 44.1 kHz stereo allocation. Parser allocations
use a bounded 16 KiB arena with a controlled error exit. The wrapper adds input
validation, explicit lookahead padding, and output-capacity checks. The vendor
directory is a SYSTEM include path; application warnings remain errors.
