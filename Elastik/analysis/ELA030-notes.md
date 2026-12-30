# ELA030 — reprise de l’environnement et rejeu des preuves ELA029

30 décembre 2026. Le nouvel environnement ne contenait plus le dossier de travail. Le checkpoint complet ELA029 a été récupéré depuis son commit public `73584a6dd53f635045d72cd821d5442434f47b40`. Le ZIP de 8 211 587 octets correspond au SHA-256 `e0ad73c27e9d462427bf33bab5ed56bbc58d437d1f74a6617fa4ed8736214c69` ; le CRC et les tailles/empreintes des 618 fichiers de son manifeste sont vérifiés.

## Vérification rétablie

Le nouveau script [replay_saved_elastic_spectral.py](../scripts/replay_saved_elastic_spectral.py) reconstruit les entrées du banc ELA029 et exécute la sonde native. Il compare la taille et le SHA-256 de chaque réponse aux résultats i386 archivés dans ELA029. Les deux rapports de référence sont eux-mêmes vérifiés par leurs empreintes fixes.

Le générateur des entrées PCM conserve exactement la structure de celui du banc original ELA029. Le rejeu couvre les 36 séquences, leurs 1 750 896 valeurs PCM de sortie et 445 383 552 octets d’états/résultats. Il rejoue aussi les treize contrôles de rejet et les quatre séquences supplémentaires : quatre canaux, rapports extrêmes 1/32 et 32, pas impairs, bornes PCM et zéros signés. Les réponses de ce second groupe représentent 190 364 octets.

Le script fonctionne avec la bibliothèque standard de Python et la sonde compilée. Il permet de contrôler les régressions sur ces cas après une reprise d’environnement. **Il n’exécute pas de nouveau le binaire i386 et ne produit pas de nouveaux cas de référence.** Les scripts de comparaison avec l’original restent disponibles et inchangés.

Les sources DSP et la sonde C++ d’ELA029 sont inchangées. Ce checkpoint ajoute le rejeu, la procédure de reprise et ses preuves ; il ne porte pas de nouvelle routine du processeur élastique.

## Référence originale à fournir de nouveau

L’ancienne pièce jointe `ElastikAU.pkg.zip` n’a pas pu être autorisée ou résolue par le service de fichiers dans ce nouvel environnement. Le dossier public ne contient pas l’installateur, conformément au périmètre des checkpoints précédents. Une recherche de ce nom dans le dépôt n’en a pas fourni de copie.

Le raccordement des nouvelles routines et leurs comparaisons i386 nécessitent de récupérer l’installateur fourni par l’utilisateur : 4 794 860 octets, SHA-256 `e72aa430ddb833de7e50d4157962caf45d8f75da105d68969cfad5a0b56c6939`. Le binaire i386 attendu conserve le SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`. L’absence concerne la copie privée courante ; les sources et preuves publiques ont été récupérées.

Les prochaines parties restent le wrapper classique, son raccordement au rééchantillonneur et à la boucle hors ligne, les autres modes nécessaires, puis le moteur hôte et l’AU. Aucun composant AU installable ni rappel de projet Logic/Live n’est validé.

## Reproduction du rejeu

```sh
python3 scripts/build_planar_sum_probe.py --kind elastic-spectral --output work/ElasticSpectralProbe
python3 scripts/replay_saved_elastic_spectral.py work/ElasticSpectralProbe \
  --platform local --output work/elastic-spectral-replay.json
```

Les sondes x86‑64, ARM64 sous QEMU et ASan+UBSan utilisent les options strictes des jalons précédents. Le relevé [verification.json](../evidence/ELA030/verification.json) décrit les configurations réellement exécutées. Les rapports indiquent explicitement `original_i386_executed_in_this_run: false`.
