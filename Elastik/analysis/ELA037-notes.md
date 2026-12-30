# ELA037 — fichiers WAVE réels du cache de rendu

30 décembre 2026. Référence : Elastik 1.5.2.3 i386, SHA-256 `5b313e738d92c438253927e8d57969ddfd99302b1d978372ac9e045490698920`.

ELA037 raccorde l’encodage WAVE au cache sur disque. Le résultat classique est écrit, fermé, rouvert, analysé et relu par le mapping puis les voix. Les tests emploient uniquement des valeurs numériques synthétiques et des répertoires temporaires propres à chaque essai. Aucun fichier original ni projet utilisateur n’est modifié.

## Writer original

[OriginalWaveWriter](../src/OriginalWaveWriter.h) traduit le writer sélectionné par le type de fichier 2. La fabrique `0x219efe` sélectionne le constructeur `0x249fea` ; sa vtable `0x3a9ae8` conduit à l’ouverture `0x24a18a`, l’ajout de frames `0x24a516` et la fermeture `0x24c486`. Les wrappers `0x1ae48c` / `0x1ae39a` créent le fichier sans métadonnées et sans séparation en fichiers mono. Le worker classique avait encore ces services liés à des fixtures dans ELA032–ELA036.

Les formats acceptés sont `0x10..0x13` et `0x40..0x45`. Les alias `0x40`, `0x41`, `0x42`, `0x43`, `0x44` deviennent respectivement `0x10`, `0x11`, `0x12`, `0x45`, `0x13` : PCM little-endian 16/24/32 bits, unsigned 8 bits et float32. Le format float64 `0x14` et les formats big-endian ne font pas partie de ce writer. Les gardes natives bornent l’API à 1–8 canaux, une fréquence positive finie dans le domaine int32 et un fichier inférieur à 2 Gio ; les entrées hors contrat de l’original ne sont pas exécutées comme références.

L’en-tête mesure 44 octets : `RIFF`, `WAVE`, `fmt ` de 16 octets, puis `data`. Le tag est 1 pour PCM, 3 pour float32. La fréquence est tronquée en int32 et le débit conserve la multiplication modulo 32 bits. Aucun chunk `fact` n’est ajouté aux fichiers float32. L’écriture entrelace les canaux via le convertisseur d’origine déjà porté, puis augmente le compteur de frames seulement si l’écriture réussit. La fermeture réécrit les tailles aux offsets 40 et 4. Elle ignore les valeurs de retour de ces deux écritures, comme l’original ; l’adaptateur physique signale en plus les erreurs du système de fichiers.

L’append extérieur de GNSoundFile (`0x1ad60a`) écrête les buffers avant conversion. Les helpers originaux `0x1626d4` / `0x161620` ont été exécutés pour vérifier les seuils float32 : `3f7ffdf8` pour 16 bits, `3f7fffef` pour 24/32 bits, `3f7dfff8` pour unsigned 8 bits et `7f7fffff` pour float32. Les comparaisons conservent les NaN. Le writer bas niveau n’applique pas implicitement cet écrêtage ; l’adaptateur de fichier l’applique sur ses copies de lecture, sans modifier la source.

## Ouverture et cache physiques

[OriginalWaveFile](../src/OriginalWaveFile.h) écrit avec `fopen`/`fwrite`/`fseek`/`fclose`, puis rouvre le vrai fichier. L’ouverture accepte strictement le layout sans métadonnées produit par ce writer, vérifie ses tailles, formats et alignements, puis exécute le parseur WAVE natif déjà porté et le lecteur PCM bufferisé. Les fichiers WAVE généraux continuent de relever des autres API du parseur.

L’échantillon rouvert possède un snapshot immuable des octets encodés. Ses lectures ont leurs propres curseurs et buffers. Il reste lisible après suppression du fichier. Ce choix fournit une durée de vie explicite au fichier du mapping ; le streaming asynchrone et les clients GN complets restent à intégrer.

`WaveCacheFiles` fournit les callbacks de présence, création de dossier, taille, date, ouverture et suppression réelles à la politique du cache ELA036. Les dates et l’horloge utilisent la même base de temps du système de fichiers. Les handles ouverts sont associés à leur chemin par références faibles, pour conserver les compteurs d’utilisation lorsque la recherche rouvre un nouveau handle. Tables GN, ordre de tri, persistance de l’index, notifications et concurrence restent des services hôtes.

## Particularité originale des fichiers très courts

Le writer ne complète pas les données PCM de longueur impaire avec un octet de padding. Le lecteur original parcourt les chunks avec la borne `position < taille_RIFF - 1`. Après le chunk `fmt `, sa position vaut 36 : avec moins de deux octets de données, il ne visite donc pas le chunk `data` et lève l’exception de lecture. Les fichiers de 44 octets vides et le fichier mono unsigned 8 bits d’une frame, de 45 octets, sont réellement écrits mais refusés à la réouverture. Ce comportement est comparé à l’i386 et conservé (`CannotRead`), sans inventer un échantillon de remplacement.

L’intégration sur disque reprend les **15 rendus non vides et 12 relectures de voix** d’ELA032. Le cas vide d’ELA032 utilisait des services de fichier simulés : son succès ne démontrait pas une réouverture sur disque. Il est donc exclu de cette comparaison de PCM et testé séparément contre le vrai lecteur dans les cas de fichiers physiques. Les 16 rendus d’ELA032 restent disponibles comme référence du worker avec ses frontières de fichier simulées.

## Vérification

| Vérification | Corpus | Comparaison par plateforme |
| --- | --- | --- |
| Writer, écrêtage, conversions et opérations de flux | 130 séquences, dont ouvertures échouées et écritures partielles | 600 701 octets ; 221 663 octets de fichiers encodés |
| Écriture physique, fermeture, réouverture, métadonnées et PCM | 44 séquences, dont trois refus de fichiers très courts | 269 013 octets ; 38 657 valeurs PCM décodées |
| Moteur classique → cache sur disque → mapping → voix | 15 rendus non vides, 12 relectures | 335 835 octets issus des empreintes i386 d’ELA032 |

Les trois corpus concordent sur Linux x86‑64/GCC, Linux ARM64/Zig sous QEMU et x86‑64 ASan+UBSan. Le writer possède 15 contrôles de contrat natifs supplémentaires ; les fichiers physiques en possèdent 30, couvrant notamment sources invalides, échec de lecture, en-têtes altérés/tronqués, réindexation d’un fichier existant, protection par compteur d’utilisation, suppression au quota et lecture du snapshot après unlink. Ces contrôles fonctionnels supplémentaires ne sont pas présentés comme une exécution de leurs équivalents GN originaux.

Les références writer/fichier exécutent les vraies instructions i386. La construction/allocation GN, l’ouverture du chemin, les primitives de flux et la livraison des exceptions y sont des frontières explicites ; les en-têtes, conversions, écrêtage et parsing ne sont pas simulés. L’intégration du moteur classique rejoue les empreintes i386 archivées : elle ne réexécute pas son DSP i386 dans ce checkpoint. Le worker et le DSP spectral ne sont pas modifiés.

[Rapports et objets](../evidence/ELA037) · [Vérification consolidée](../evidence/ELA037/verification.json). Deux objets Mach-O ARM64, writer et adaptateur de fichier, sont compilés et leur en-tête `MH_OBJECT` vérifié. Ils ne constituent pas un composant AU ; aucune exécution macOS, aucun `auval` ni rappel de projet Logic/Live n’a eu lieu ici.

L’[archive d’analyse](ELA037-original-wave-writer-decompiled.zip) contient les 18 fonctions sélectionnées avec C, assembleur et audit. Dix sont nouvelles dans l’inventaire : total **709 fonctions analysées**, distinct du nombre de fonctions portées. Le helper sans FDE `0x1626d4` est borné explicitement à 227 octets : prologue à `0x1626d4`, dernières instructions `pop ebp; ret` à `0x1627b5..0x1627b6`, prochain prologue à `0x1627b8`. Ses tables de saut et celles de l’ouverture nécessitent la lecture des instructions ; les limites de la décompilation ne remplacent pas les comparaisons d’exécution.

## Reproduction

Depuis le dossier Elastik, avec Python 3 et un compilateur C++17 (Xcode sur Mac, GCC/Clang sur Linux) :

```sh
python3 scripts/build_planar_sum_probe.py --kind wave-writer --output work/WaveWriterProbe
python3 scripts/replay_saved_wave_cache.py evidence/ELA037/wave-writer-host.json work/WaveWriterProbe --platform local --output work/writer-replay.json
python3 scripts/build_planar_sum_probe.py --kind wave-file --output work/WaveFileProbe
python3 scripts/replay_saved_wave_cache.py evidence/ELA037/wave-file-host.json work/WaveFileProbe --platform local --output work/file-replay.json
python3 scripts/build_planar_sum_probe.py --kind disk-classic-render --output work/DiskClassicRenderProbe
python3 scripts/replay_saved_classic_sample_render.py evidence/ELA032/classic-render-host.json work/DiskClassicRenderProbe --skip-empty --platform local --output work/disk-classic-replay.json
```

Ces replays utilisent la bibliothèque standard Python et les références publiques synthétiques. Pour réexécuter les instructions i386, fournir en privé l’original épinglé à `reference/Elastik.i386`, installer `requirements-probe.txt`, puis employer `scripts/compare_original_wave_writer.py` ou `scripts/compare_original_wave_file.py` avec les sondes correspondantes. Les deux comparateurs acceptent également `--arm64-probe`, `--qemu`, `--arm64-output`, `--sanitized-probe` et `--sanitized-output`. Les options exactes des compilations et les empreintes des objets figurent dans `verification.json`.

Prochaine étape : index persistant et services GN de fichier, clients, événements et tri ; puis entrées réelles de banque, remplacement des voix actives, autres processeurs et intégration AU/macOS. Les formats AIFF/SND/SDII et l’écriture des chunks de métadonnées WAVE restent hors de ce jalon. **Aucun AU installable n’est disponible.**
