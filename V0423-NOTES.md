# F125 Enhanced v0.4.23 — fine live colour
- Contrast 50..150%, vibrancy and colour temperature -100..100%, all in 5% steps.
- INI still stores actual percentages; existing values remain valid.
- Rockport and other controls unchanged; custom bloom still fixed at startup as in v0.4.22.
- Native colour variants compiled on demand and cached for original PSO lifetime; unsupported descriptors fall back safely. First use can hitch and cache grows with unique settings. No in-flight eviction.
- Experimental: verify live updates, loading and replay stability on actual game.
