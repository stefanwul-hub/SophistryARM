# Elastik 1 — portage ARM64 en cours, ELA027

Le portage vise à rouvrir les anciens projets Audio Unit utilisant Elastik 1. L’original est Elastik 1.5.2.3, Intel 32 bits / PowerPC 32 bits, identité `aumu/ELSK/UBER`.

ELA027 porte le rééchantillonneur flottant utilisé dans le traitement élastique. Les tables, l’historique et **124 941 trames de sortie sur 74 séquences** concordent bit à bit avec le noyau i386, notamment sur ARM64 sous QEMU. [Notes et reproduction ELA027](analysis/ELA027-notes.md) · [Preuves](evidence/ELA027)

Les autres étages du processeur élastique, le cache des sons transformés, la synchronisation hôte et l’intégration Cocoa/AU restent à établir. Ce jalon est un checkpoint de développement. [Document de reprise](ELASTIK_REPRISE.md) · [État du portage](elastik-status.json)

Le [checkpoint complet ELA027](Elastik-ELA027-complet-checkpoint.zip) réunit sources, preuves et analyse. L’installateur de référence est conservé à part. [Périmètre de publication](PUBLICATION_AUTHORIZATION.json)
