# Written beside the just-linked executable. No build writes to a distribution directory.
file(SHA256 "${APP}" binary_sha)
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/../resources/help/learning_center.sqlite" catalog_sha)
file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/../resources/icons/Q_MES.ico" icon_sha)
file(WRITE "${APP}.build-info"
    "Configuration=${CONFIG}\n"
    "QtVersion=${QT_VERSION}\n"
    "AnalyticsOnly=${ANALYTICS_ONLY}\n"
    "BinaryHash=${binary_sha}\n"
    "CatalogHash=${catalog_sha}\n"
    "IconHash=${icon_sha}\n")
