# ELA038 — reconstruction de l’index du cache

30 décembre 2026. Référence : Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA038 permet de retrouver les rendus WAVE déjà présents à partir d’un cache neuf. Le parcours de démarrage original ne recharge pas un fichier d’index sérialisé : l’initialiseur `0x7acfa` choisit le dossier, appelle `0x7ac5c`, puis reconstruit les métadonnées par le scan récursif `0x7ab46`. Les mentions d’un « index persistant à implémenter » dans les jalons précédents étaient une hypothèse ; cette observation précise le mécanisme réellement utilisé dans ce parcours.

## Politique portée

[OriginalRenderCacheDirectory](../src/OriginalRenderCacheDirectory.h) traduit le scan `0x7ab46`, le rafraîchissement `0x7ac0a`, le changement de dossier `0x7ac5c`, le vidage récursif `0x7afae` et son enveloppe `0x7b112`. Le corps `0x786fe` enregistre le chemin dans la préférence `renderBufferDir`. Le dossier par défaut analysé dans `0x79886` est `Documents/ElastikRenderCache` ; sa résolution depuis le dossier utilisateur reste un service hôte explicite.

Le scan parcourt chaque snapshot de répertoire dans l’ordre fourni par le service de fichiers. Un sous-dossier est visité récursivement. Un autre chemin est retenu uniquement si les prédicats « fichier » puis « fichier audio reconnu » réussissent. La fabrique de métadonnées `0x1c5c30` capture alors le chemin, une seule observation de sa taille et sa date. La canonicalisation conserve les règles de préfixe d’ELA036, y compris les préfixes sans frontière de dossier.

Le rafraîchissement efface les métadonnées précédentes et recalcule la comptabilité depuis les nouvelles entrées. Il conserve les compteurs d’utilisation. Il n’appelle pas la publication, dont l’observation des tailles et la comptabilité diffèrent, et ne déclenche pas de nettoyage au quota. Un changement vers le même dossier provoque encore un scan et l’enregistrement de la préférence. Le setter explicite ignore le retour de la création du dossier, comme l’original ; le résolveur du dossier par défaut, lui, doit avoir créé son dossier ou signaler un échec. L’adaptateur natif convertit cet échec de résolution/création en absence de chemin avant de modifier la racine ou la préférence.

L’initialisation complète `0x7acfa`, son choix de quota (256 MiB en l’absence de préférence), la création des workers et la fermeture `0x7aa36` sont analysés, sans prétendre porter leur runtime de threads et de préférences dans ce jalon.

## Vidage manuel

Le vidage manuel diffère du nettoyage au quota. Il visite tous les chemins non répertoires, même non audio et non indexés. Il n’impose aucune ancienneté minimale. La présence d’un objet dans la table d’utilisation protège son chemin, y compris avec une valeur zéro ou négative. Une suppression réussie retire la métadonnée correspondante ; une suppression échouée livre le diagnostic au service hôte. Après récursion, un sous-dossier dont le nouveau snapshot est vide peut être supprimé ; le retour de cette suppression n’est pas utilisé. La racine elle-même est conservée.

Le total est recalculé depuis les métadonnées survivantes, sans nouvelle observation des tailles. Une entrée devenue absente et invisible dans les snapshots peut donc rester dans l’index après le vidage, jusqu’au prochain scan complet. Ces comportements sont conservés et comparés à l’i386.

## Services physiques et limites

`WaveCacheFiles` fournit maintenant les snapshots avec `std::filesystem::directory_iterator`, la reconnaissance des WAVE de cache, la suppression des dossiers vides et la livraison du chemin de préférence. Le propriétaire fournit explicitement le chemin par défaut résolu ; les tests ne consultent ni ne modifient le dossier Documents réel. Les créations, lectures et suppressions sont limitées aux répertoires temporaires propres aux essais.

Cette liaison physique reconnaît les fichiers **WAVE sans métadonnées produits par ELA037**, avec extension `.wav` ou `.wave` et comparaison ASCII insensible à la casse. Elle emploie le lecteur WAVE natif existant. Les fichiers trop courts refusés par le lecteur original restent exclus. Les enfants symboliques sont omis et l’ordre des snapshots est celui du système de fichiers.

La routine originale `0x1ac20c`, analysée ici, possède un périmètre plus large : préférence `GNSoundFileReadsAllFileTypes`, types GN, mémo global de reconnaissance et fabrique AIFF/WAVE/SND/SDII. Ce mémo, les types complets et cette préférence ne sont pas portés par le filtre WAVE de l’adaptateur. Le comparateur de la politique reçoit donc explicitement les résultats de reconnaissance et les snapshots comme frontières ; il ne présente pas ces résultats injectés comme une exécution de `0x1ac20c`.

Les tables/tri GN, le stockage original des préférences, les clients de fichier, le streaming asynchrone, la concurrence et les événements restent des services à intégrer. Les handles rouverts possèdent toujours un snapshot encodé en mémoire, conformément à ELA037.

## Vérification

| Vérification | Résultat par configuration |
| --- | --- |
| Vrai scan, retarget, rafraîchissement et vidage i386 | 58 séquences, 748 transitions, 6 006 événements, 4 482 852 octets concordants |
| Fichiers physiques, Unicode, protection, vidage et changements de dossier | 20 contrôles natifs |
| Deux processus distincts | Le premier écrit deux fichiers et se termine ; le second retrouve les deux entrées, 344 octets comptabilisés et le PCM attendu |
| Classique → WAVE → cache/mapping neufs → voix | 15 rendus non vides et 12 relectures, 335 835 octets conformes aux empreintes i386 d’ELA032 |

Ces vérifications passent sur Linux x86‑64/GCC, Linux ARM64/Zig sous QEMU et x86‑64 ASan+UBSan. Huit contrôles supplémentaires rejettent des services ou chemins invalides. La régression ELA036 est recompilée et rejouée sur x86‑64 : 89 séquences, 1 023 transitions et 963 892 octets identiques.

Le test de reprise en deux processus ne partage aucun objet mémoire : seul un dossier isolé explicitement fourni transporte les deux fichiers entre les exécutions. C’est une vérification du cache natif ; aucun redémarrage de Logic/Live ni rappel d’un projet utilisateur n’est démontré.

Le test classique crée des tables, un cache, un service de fichiers, un contrôleur de jobs et un mapping neufs. Il ne leur copie ni les métadonnées ni un handle de l’échantillon rendu. Le scan retrouve le fichier et le mapping sélectionne le cache sans nouvelle exécution de rendu, publication ou notification. Les 15 rendus et 12 relectures emploient ensuite ce handle rouvert. Dans ce test, ces objets neufs sont dans le même processus ; la séparation réelle en deux processus est testée indépendamment ci-dessus. L’entrée préparée et les services de tables/notifications restent sérialisés. Les DSP et le worker ne changent pas et leur i386 n’est pas réexécuté dans ce rejeu.

Le rendu vide d’ELA032 reste exclu du rejeu PCM sur disque avec `--skip-empty`, pour le refus original des fichiers WAVE de moins de deux octets de données déjà vérifié dans ELA037.

[Rapports consolidés](../evidence/ELA038/verification.json) · [Preuves](../evidence/ELA038). Trois objets Mach-O ARM64 `MH_OBJECT` compilent : politique du cache, parcours des dossiers et adaptateur WAVE. Aucun exécutable macOS ni AU n’est lié ou exécuté. L’[archive d’analyse](ELA038-original-cache-directory-decompiled.zip) contient les 20 fonctions sélectionnées avec C/ASM/audit, dont 18 nouvelles : **727 fonctions analysées**, ce qui ne mesure pas le nombre de fonctions portées ni l’achèvement du plugin.

## Reproduction

Depuis le dossier Elastik, avec Python 3 et un compilateur C++17 :

```sh
python3 scripts/build_planar_sum_probe.py --kind cache-directory --output work/CacheDirectoryProbe
python3 scripts/replay_saved_cache_directory.py evidence/ELA038/cache-directory-host.json work/CacheDirectoryProbe --platform local --output work/cache-directory-replay.json
python3 scripts/build_planar_sum_probe.py --kind wave-cache-restart --output work/WaveCacheRestartProbe
python3 scripts/verify_wave_cache_restart.py work/WaveCacheRestartProbe --platform local --output work/physical-restart.json
python3 scripts/build_planar_sum_probe.py --kind restarted-classic-render --output work/RestartedClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json work/RestartedClassicRenderProbe --skip-empty --platform local --output work/restarted-classic-render.json
```

Les replays et les tests physiques utilisent uniquement la bibliothèque standard de Python, les sources et les références publiques synthétiques. Le comparateur `scripts/compare_original_render_cache_directory.py` réexécute l’i386 épinglé fourni en privé à `reference/Elastik.i386`, avec `requirements-probe.txt` installé. Il accepte les sondes ARM64 et ASan+UBSan comme les comparateurs précédents. Les options de compilation et les empreintes des objets sont enregistrées dans `verification.json`.

La suite concerne les services natifs de tables/tri, de fichiers/clients, de workers et d’événements, puis les banques réelles, les voix déjà actives, les autres processeurs et l’AU. **Aucun AU installable n’est disponible.**
