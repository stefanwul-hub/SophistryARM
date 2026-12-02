# Elastik 1 — portage ARM64 en cours, ELA029

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA029 relie les cinq étapes du cœur spectral classique : FFT, sélection des pics, traitement des transitoires, propagation de phase et reconstruction PCM. Les **1 750 896 valeurs PCM de 36 séquences** concordent bit à bit avec les instructions i386, notamment sur ARM64 sous QEMU. [Notes et reproduction ELA029](analysis/ELA029-notes.md) · [Preuves](evidence/ELA029)

Le mode alternatif de phase, les changements de paramètres, le wrapper classique et son raccordement au rééchantillonneur et à la boucle hors ligne, le cache des sons transformés, la synchronisation hôte et l’intégration Cocoa/AU restent à établir. Ce jalon est un checkpoint de développement. [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA029](Elastik-ELA029-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur de référence est conservé à part. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
