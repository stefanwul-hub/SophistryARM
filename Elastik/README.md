# Elastik 1 — portage ARM64 en cours, ELA040

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA040 porte les clients de fichiers et leurs deux fenêtres de cache. Les **41 séquences / 3 856 transitions** concordent avec l’i386 sur x86‑64, ARM64/QEMU et ASan+UBSan. Les **28 contrôles natifs** vérifient aussi un vrai WAVE, la propriété des fichiers, la libération et des lectures pendant le remplissage depuis un worker. Les **15 rendus classiques non vides et 12 relectures** d’ELA032 gardent leurs empreintes lorsque les voix passent par ces clients et le cache PCM natif. [Notes et reproduction ELA040](analysis/ELA040-notes.md) · [Preuves](evidence/ELA040)

Le registre partagé des clients de mappings/voix, l’ordonnancement des workers et la boucle principale macOS, les autres processeurs et l’intégration AU restent à terminer. Le banc pompe explicitement les notifications et le timer du cache ; aucun hôte Audio Unit n’est testé ici. **Aucun composant AU installable n’est disponible.** [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA040](Elastik-ELA040-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur original reste privé. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
