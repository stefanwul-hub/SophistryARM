# Elastik 1 — portage ARM64 en cours, ELA028

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA028 porte les FFT réelles et le fenêtrage/reconstruction des blocs du moteur élastique classique. Les **384 cas FFT** et **918 480 valeurs PCM sur 27 séquences de blocs** concordent bit à bit avec les instructions i386, notamment sur ARM64 sous QEMU. [Notes et reproduction ELA028](analysis/ELA028-notes.md) · [Preuves](evidence/ELA028)

Les calculs de phase et de modification spectrale, leur raccordement au rééchantillonneur et à la boucle hors ligne, le cache des sons transformés, la synchronisation hôte et l’intégration Cocoa/AU restent à établir. Ce jalon est un checkpoint de développement. [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA028](Elastik-ELA028-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur de référence est conservé à part. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
