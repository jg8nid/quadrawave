# Quadrawave: ITU Region 1–3 band-plan templates

These files are editable reception presets derived from the supplied Japanese Quadrawave band-plan export. They are not an exhaustive ITU frequency allocation table, a complete IARU mode-by-mode band plan, or a list of legally authorized transmit frequencies. Countries can differ within a region; primary/secondary status and footnotes are not represented in the JSON. The user must adjust entries for local regulations and intended reception.

Import a single `quadrawave-bands-region-N.json` through File → Import → Band plans. Choose replacement only after backing up your current band plans; adding will keep the existing plans and can introduce overlapping bands. Each region uses distinct IDs. The source file remains unchanged, and personal last-used frequencies are not included.

The template retains the example's broadcast and amateur band selection, colours, and most tuning steps and default receive modes. It uses one regional range each for 160 m and 80 m, rather than the source file's Japanese national sub-bands. The 60 m entry is a general allocation reference, not a statement that operation is authorized in a given country. A missing mode means the current receive mode is kept. The selected receive mode and tuning step are convenience defaults, not permitted emission modes, channel plans, or transmission bandwidth limits. Band endpoints in Quadrawave are inclusive.

Differences applied:

| Band | Region 1 | Region 2 | Region 3 |
|---|---|---|---|
| 160 m amateur | 1810–1850 kHz | 1800–2000 kHz | 1800–2000 kHz |
| 80 m amateur | 3500–3800 kHz | 3500–4000 kHz | 3500–3900 kHz |
| 40 m amateur | 7000–7200 kHz | 7000–7300 kHz | 7000–7200 kHz |
| 41 m broadcast | 7200–7450 kHz | 7300–7400 kHz | 7200–7450 kHz |
| 75 m broadcast | 3950–4000 kHz | not included | 3900–4000 kHz |
| 6 m amateur | 50–52 MHz | 50–54 MHz | 50–54 MHz |
| 2 m amateur | 144–146 MHz | 144–148 MHz | 144–148 MHz |
| 1.25 m amateur | not included | 220–225 MHz | not included |
| 70 cm amateur | 430–440 MHz | 420–450 MHz | 430–440 MHz |
| 33 cm amateur | not included | 902–928 MHz | not included |
| 23 cm amateur | 1240–1300 MHz | 1240–1300 MHz | 1240–1300 MHz |
| 13 cm amateur | 2300–2450 MHz | 2300–2450 MHz | 2300–2450 MHz |
| 9 cm amateur | not included | 3300–3500 MHz | 3300–3500 MHz |
| 5 cm amateur | 5650–5850 MHz | 5650–5925 MHz | 5650–5850 MHz |
| 3 cm amateur | 10.0–10.5 GHz | 10.0–10.5 GHz | 10.0–10.5 GHz |

The 1.25 m and 33 cm Region 2 bands, the 13 cm band in all regions, and the 9 cm band in Regions 2 and 3 are included as reception ranges. Availability, service priority, and conditions vary by administration; portions are shared with other services and 9 cm contains radio astronomy allocations. The 70 cm Region 2 range follows the IARU Region 2 planning range; availability varies by administration. Region 1 160 m allocations outside 1810–1850 kHz are country-specific and are excluded. Region 1 6 m national provisions also vary. MF broadcasting uses a 9 kHz step in Regions 1/3 and a 10 kHz step in Region 2 as editable defaults; local channel plans can differ. VHF sound broadcasting defaults to 87.5–108 MHz with a 100 kHz step for all templates; regional or national exceptions (including the Japanese lower range) are not included. ITU broadcast allocations do not themselves imply that every frequency carries FM sound broadcasting.

References consulted 2026-12-28:

- ITU Radio Regulations, 2024 edition, Article 5 (regional allocations and footnotes): https://www.itu.int/pub/R-REG-RR
- ITU terrestrial broadcasting allocation tables: https://www.itu.int/en/ITU-R/terrestrial/broadcast/Pages/Bands.aspx
- IARU Region 1 band plans: https://www.iaru-r1.org/on-the-air/band-plans/
- IARU Region 2 band plan: https://www.iaru-r2.org/en/on-the-air/band-plans/
- IARU Region 3 band plan, revision 2 (November 2024): https://www.iaru-r3.org/wp-content/uploads/2025/01/R3-004-Band-Plans-IARU-Region-3.pdf
