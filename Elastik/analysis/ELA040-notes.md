# ELA040 — clients de fichiers et lecture des voix par le cache natif

31 décembre 2026. Référence : Elastik 1.5.2.3 i386, SHA‑256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA040 porte le cycle des clients de `GNSoundFile`, avec leurs deux fenêtres de cache, et fournit un adaptateur natif possédant le fichier ouvert. Le banc classique lit désormais les voix par ces vrais clients et le cache PCM porté, avec `direct=false`. Les algorithmes DSP restent inchangés. Aucun AU installable n’est disponible.

## Politique originale

[OriginalFileClients](../src/OriginalFileClients.h) reprend la fabrique `0x1aca46`, la libération `0x1ae634`, l’initialisation `0x1f0a04`, le changement de fichier `0x1f0b20`, les plages `0x1f0b98` / `0x1f0c06`, les helpers `0x1aee34` / `0x1aef64` et l’invalidation `0x1f0d32`. Le fichier crée paresseusement son cache, prend deux enregistrements et garde ses clients dans l’ordre d’inscription. Allocation, références et liste GN sont représentées par des services et des objets natifs.

La libération originale ne désactive **que l’enregistrement de lecture**. Elle efface ensuite les deux pointeurs du client et le retire de la liste. Tant qu’un autre client garde le cache vivant, l’ancien enregistrement d’anticipation reste actif. Le prochain client peut reprendre l’enregistrement de lecture et allonger la table pour sa seconde fenêtre. Le dernier client arrête le timer et libère tout le cache ; une acquisition ultérieure crée un cache neuf. Cette particularité est conservée, sans fuite de mémoire après destruction du cache.

`set_range` borne un compte négatif à zéro. Un compte nul est mémorisé et retourne immédiatement, en laissant l’ancienne anticipation intacte. Appeler explicitement le helper d’anticipation avec ce compte nul l’invalide. Dans ce helper, `before` est ignoré ; le compte ne sert que de condition d’entrée. L’étendue va de `first` à `first + trunc(after × sample_rate)`, puis suit les bornes originales. Les cas NaN, infinis, débordements 32 bits et fichiers sans lecteur sont comparés dans le banc de politique, sans exécuter de remplissage hors du domaine mémoire valide.

**La préparation `0x1f0c06` fait deux remplissages** : demande immédiate, remplissage, élargissement de la fenêtre de lecture par `0x1aecf0` avec `before/after`, puis nouveau remplissage. Même une demande hors fichier qui conserve une ancienne fenêtre peut déclencher ces deux appels. La première décompilation s’arrêtait au premier wrapper `0x1acb1a`, mal inféré comme non retournant. Le désassemblage complet et l’exécution i386 ont confirmé la suite. Le script Ghidra fixe les signatures des wrappers de retour et les cinq arguments du client ; l’archive finale contient le corps complet.

L’invalidation efface les deux plages, sans désactiver les enregistrements ni réinitialiser la plage mémorisée. Le constructeur original ne renseigne pas le pointeur d’anticipation ; la fabrique le renseigne avant usage. Un contrôle natif vérifie cette initialisation partielle. L’adaptateur rejette les acquisitions dépassant la capacité disponible avant l’écriture qui serait hors limites dans l’original.

## Adaptateur natif

[CachedSampleFile](../src/CachedSampleFile.h) garde un `OpenedSample` fort, une copie des métadonnées et le stockage du cache. Les clients ont une adresse stable et libèrent leur inscription à leur destruction. Le propriétaire du conteneur peut disparaître avant ses clients ; ceux-ci maintiennent la source en vie. Un hôte doit réutiliser un conteneur pour les clients d’un même fichier ouvert : deux appels indépendants à `create()` possèdent deux états de cache distincts. Le registre partagé des mappings et voix reste à raccorder.

Les structures de table, blocs PCM et scratch sont alloués à leur taille native. Le scratch est possédé par fichier, au lieu du global GN d’origine. Les nouveaux buffers PCM sont initialisés à zéro par le service d’allocation ; c’est un choix de la liaison native, pas une affirmation sur les octets non initialisés de l’allocateur original. Le contrat traduit exige des allocations réussies ; l’adaptateur termine en cas d’échec mémoire. Les formats/canaux, tailles signées 32 bits, callbacks et taux sont contrôlés à l’entrée.

Un mutex récursif sérialise les clients distincts, le remplissage et la lecture. L’appelant sérialise les méthodes d’un client avec sa propre libération/destruction. Le handle bas niveau est utilisé pendant que son client reste attaché et que son verrou est détenu. La copie de métadonnées évite de modifier le cache du fichier source. Le lecteur WAVE conserve toujours un snapshot encodé en RAM : ce jalon ne fournit pas de streaming disque asynchrone.

Le timer original de 0,2 seconde est configuré et son cycle est comptabilisé. `pump()` invoque explicitement son callback porté. **Aucun timer système périodique ni boucle macOS n’est installé.** Un cache manquant produit le zéro/échec et prépare sa demande, sans inventer de remplissage synchrone sur la lecture. `prepare()` et `pump()` effectuent les remplissages prévus.

## Vérification

| Série | Résultat par configuration |
| --- | --- |
| Politique exécutée dans le vrai i386 | 41 séquences, 3 856 transitions, 4 265 événements, 1 699 140 octets d’états normalisés et traces concordants |
| Fichier WAVE physique et clients natifs | 28 contrôles, dont propriété, cache manquant, limites de blocs, réutilisation, libération et recréation |
| Concurrence bornée du cache natif | 512 appels de remplissage dans un vrai worker pendant 512 lectures sur le propriétaire |
| Chaîne classique avec lecture des voix par les clients/cache natifs | 15 rendus non vides, 12 relectures, 335 835 octets conformes aux références i386 d’ELA032 |

Les trois séries passent sur Linux x86‑64/GCC, Linux ARM64/Zig sous QEMU et x86‑64 ASan+UBSan. Onze contrôles natifs supplémentaires vérifient l’initialisation partielle et refusent les opérations sans inscription, les doublons, les services absents et la capacité insuffisante. ASan+UBSan ne prouvent pas l’absence générale de courses ; le test concurrent couvre ce protocole borné avec les verrous de l’adaptateur.

Le comparateur i386 exécute les vraies instructions de création/libération des clients, getters/setters, plages, acquisition/libération/demandes des enregistrements et arrêt du timer. La construction du cache, le rappel de remplissage, la base/allocation/référence/liste GN, le getter de métadonnées du lecteur et l’annulation du timer sont liés. Le remplissage réel porté est exercé séparément par le test WAVE et par les voix ; le comparateur de politique ne prétend pas réexécuter ce producteur i386 à chaque demande.

L’intégration conserve le worker, les notifications, le fichier physique, le scan avec nouveaux objets et la réutilisation sans second rendu d’ELA039. À la relecture, elle crée deux vrais clients natifs, prépare le cache et passe son handle non direct à `render_program_voice` sous verrou. Le raccordement complet de ces clients au registre du mapping et aux voix déjà actives n’est pas encore fait. Le DSP i386 n’est pas réexécuté dans ce rejeu ; ses empreintes viennent d’ELA032. Le cas vide reste exclu avec `--skip-empty`, selon le refus du vrai lecteur WAVE établi en ELA037.

[Rapport consolidé](../evidence/ELA040/verification.json) · [Commandes de compilation](../evidence/ELA040/build-commands.json). Deux objets Mach‑O ARM64 compilent et leurs en-têtes `MH_OBJECT` sont vérifiés. Aucun exécutable macOS ni AU n’est lié ou exécuté. L’[archive d’analyse](ELA040-original-file-clients-decompiled.zip) contient C, ASM et audit des 26 fonctions sélectionnées, dont 15 nouvelles : **764 fonctions analysées**, distinct du nombre de fonctions portées et de l’achèvement du plugin.

## Reproduction

Depuis `Elastik`, avec Python 3 et un compilateur C++17 :

```sh
python3 scripts/build_planar_sum_probe.py --kind file-clients --output work/FileClientProbe
python3 scripts/replay_saved_file_clients.py evidence/ELA040/file-clients-host.json work/FileClientProbe --platform local --output work/file-clients.json
python3 scripts/build_planar_sum_probe.py --kind cached-file --output work/CachedFileProbe
python3 scripts/verify_cached_file.py work/CachedFileProbe --platform local --output work/cached-file.json
python3 scripts/build_planar_sum_probe.py --kind file-client-classic-render --output work/FileClientClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json work/FileClientClassicRenderProbe --skip-empty --platform local --output work/classic-file-clients.json
```

Ces replays utilisent la bibliothèque standard de Python et les références publiques synthétiques. Le test WAVE crée et supprime uniquement son dossier temporaire. Pour réexécuter l’i386, fournir l’image épinglée en privé à `reference/Elastik.i386`, installer `requirements-probe.txt` et utiliser `compare_original_file_clients.py`. L’installateur et les banques/projets utilisateur ne sont pas publiés.

Suite : registre de fichiers/clients partagé avec le remplacement du mapping et les voix actives, registre et ordonnancement des workers, boucle principale macOS, banques réelles, processeurs restants et AU. Aucun rappel de projet Logic/Live n’est validé.
