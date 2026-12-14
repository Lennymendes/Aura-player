# Google Drive dans Aura (Premium)

Aura lit votre musique stockée sur Google Drive avec son propre moteur, en bit-perfect, comme un fichier local :
« Mon Drive », « Partagés avec moi » et les Drive partagés. NextDSP ne paie rien à Google et n'a accès à rien :
chaque utilisateur connecte **son propre client Google** (gratuit), et Aura ne demande que la lecture seule
(`drive.readonly`).

## 1. Créer son client Google (une fois, 5 minutes)

1. Ouvrez <https://console.cloud.google.com>, créez un projet (le nom est libre, par exemple « Aura »).
2. « API et services › Bibliothèque » : activez **Google Drive API**.
3. « Écran de consentement OAuth » : type **Externe**, renseignez un nom et votre adresse, ajoutez-vous comme
   utilisateur de test si demandé, puis cliquez sur **Publier l'application** pour la passer **En production**.
   En mode « Test », Google invalide la connexion au bout de 7 jours.
4. « Identifiants › Créer des identifiants › ID client OAuth » : type **Application de bureau**. Téléchargez le
   fichier JSON (`client_secret_….json`).

## 2. Connecter Aura

1. Réglages › Bibliothèque & Réseau › Google Drive : **Importer le fichier JSON Google…** (ou collez le Client ID et
   le Client Secret).
2. **Se connecter avec Google…** : votre navigateur s'ouvre. Google affiche « Cette application n'a pas été validée » :
   c'est votre propre application, cliquez sur **Paramètres avancés**, puis **Continuer**.
3. La page Google Drive s'ouvre : parcourez vos dossiers et choisissez **Ajouter ce dossier à la bibliothèque**.

Les morceaux apparaissent au fur et à mesure de leur lecture (tags et format lus par requêtes Range, 4 fichiers à la
fois). La bibliothèque se resynchronise au lancement, puis toutes les 30 minutes, ou avec **Resynchroniser**.

## Ce qu'il faut savoir

- **Dans la bibliothèque** : les albums et morceaux Drive portent un badge bleu « DRIVE » (le NAS garde le sien) ;
  Bibliothèque › filtre de source « Toutes les sources / Local / NAS / Google Drive ». Clic droit › « Retirer de la
  bibliothèque (Google Drive) » sur un morceau ou un album : il en sort et les synchronisations le laissent de côté ;
  page Google Drive › « Remettre les morceaux retirés » pour les retrouver.
- **Journal** : `gdrive.log` (à côté d'`audio.log`, 2 Mo, les lignes les plus récentes gardées) raconte chaque
  lecture Drive : ouverture du flux (taille, octets déjà en cache), chaque requête Range (plage, code HTTP, durée),
  nouveaux essais, renouvellement du jeton, attente du lecteur de plus de 500 ms, sauts, interruptions, fermeture ;
  et chaque synchronisation. Réglages › À propos › « Exporter les journaux » l'inclut.

- **Formats** : tous les formats audio d'Aura (FLAC, ALAC, WAV, AIFF, DSF, DFF, WavPack, Opus, MP3, Ogg…). Les
  feuilles `.cue` et les images SACD `.iso` sont ignorées sur Drive pour l'instant (elles demandent un fichier local).
- **Cache** : les morceaux lus sont gardés sur le disque (4 Go par défaut, de 1 à 64 Go dans les réglages, bouton
  « Vider le cache »). Les plus anciens partent quand la limite est atteinte, jamais un morceau en cours de lecture ni
  le suivant préchargé pour l'enchaînement sans blanc.
- **Sécurité** : les jetons sont dans `accounts.json` du dossier de données d'Aura, lisible par vous seul (0600),
  écrit de façon atomique, jamais dans les journaux, ni dans Aura Remote ni dans le Stream Deck. **Déconnecter**
  révoque l'accès chez Google et retire les morceaux Drive de la bibliothèque (vos fichiers restent sur Drive) ;
  « Déconnecter et vider le cache » efface aussi le cache.
- **Aucun secret dans l'application** : NextDSP peut compiler ses propres essais avec `NX_GDRIVE_CLIENT_ID` /
  `NX_GDRIVE_CLIENT_SECRET` (options CMake ou variables d'environnement) ; la version publiée n'en contient aucun.
- **Hors ligne** : pas encore de copie hors ligne d'un dossier Drive ; un morceau déjà dans le cache se relit sans réseau.

## Pour les développeurs

- `Source/Providers/RangeStream.*` : flux par requêtes Range (206 ou 200), cache disque par blocs de 1 Mo, LRU qui
  épargne les fichiers ouverts, reprises sur 429 / 403 / 5xx / coupure, 401 → jeton renouvelé.
- `Source/Providers/GoogleAuth.*` : OAuth 2.0 pour applications de bureau, PKCE S256, `state`, port choisi par le
  système sur 127.0.0.1, rafraîchissement 2 min avant expiration et sur 401, révocation.
- `Source/Providers/GoogleDriveProvider.*` : parcours des dossiers, indexation paginée (`supportsAllDrives`,
  `includeItemsFromAllDrives`), API changes (jeton de page expiré → resynchronisation complète sans doublon), pochettes
  `cover.*` / `folder.*` téléchargées avec le jeton, `openStream` pour le moteur.
- Tests : sections 162 à 166 du banc d'essai, sur un faux Google (`Tests/MockHttpServer.h`).
