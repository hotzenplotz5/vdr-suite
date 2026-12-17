GenreOverview GenreIndexRepository::overview(
    const std::string& backendId,
    const std::string& targetType,
    std::int64_t fromTime,
    std::int64_t untilTime,
    const std::string& locale) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    GenreOverview result;
    result.backendId = normalizeBackendId(backendId);
    result.targetType = targetType;
    result.fromTime = fromTime;
    result.untilTime = untilTime;
    if (!ensureSchemaLocked() || !isValidTargetType(targetType)) return result;

    std::string timePredicate;
    if (targetType == "program-event")
    {
        timePredicate = " AND b.end_time>? AND b.start_time<? ";
    }

    const std::string effectiveRecordingGenreJoin =
        targetType == "recording"
            ? " AND NOT (a.source_kind='recording-metadata' AND EXISTS ("
              "SELECT 1 FROM suite_metadata_assignments ma "
              "WHERE ma.metadata_target_id=b.metadata_target_id "
              "AND ma.assignment_state='selected' "
              "AND ma.manual_assignment=1 "
              "AND ma.relationship_locked=1)) "
            : "";

    // The recording totals drive this LEFT JOIN from active bindings. SQLite
    // can otherwise choose the covering backend/type index and scan every
    // assignment for each binding. Use the existing target index for the
    // per-binding lookup; leave EPG window planning unchanged.
    const std::string assignmentIndex = targetType == "recording"
        ? "INDEXED BY idx_suite_metadata_genre_assignments_target " : "";
    const std::string totalsSql =
        "SELECT COUNT(DISTINCT b.metadata_target_id),COUNT(a.genre_id) "
        "FROM suite_metadata_target_bindings b LEFT JOIN suite_metadata_genre_assignments a " +
        assignmentIndex +
        "ON a.metadata_target_id=b.metadata_target_id "
        "AND a.backend_id=b.backend_id AND a.target_type=b.target_type " +
        effectiveRecordingGenreJoin +
        "WHERE b.backend_id=? AND b.target_type=? AND b.lifecycle_state='active'" + timePredicate + ";";
    sqlite3_stmt* totals = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), totalsSql.c_str(), -1, &totals, nullptr) == SQLITE_OK)
    {
        bindText(totals, 1, result.backendId);
        bindText(totals, 2, targetType);
        if (targetType == "program-event")
        {
            sqlite3_bind_int64(totals, 3, fromTime);
            sqlite3_bind_int64(totals, 4, untilTime);
        }
        if (sqlite3_step(totals) == SQLITE_ROW)
        {
            result.distinctItemCount = sqlite3_column_int(totals, 0);
            result.assignmentCount = sqlite3_column_int(totals, 1);
        }
    }
    sqlite3_finalize(totals);

    // On the real recording index, scanning assignments first also visits
    // inactive bindings. Drive the grouping from active backend bindings,
    // with the same existing per-target lookup as totals. Keep EPG planning.
    const std::string groupingJoin = targetType == "recording"
        ? "FROM suite_metadata_target_bindings b "
          "CROSS JOIN suite_metadata_genre_assignments a "
          "INDEXED BY idx_suite_metadata_genre_assignments_target "
        : "FROM suite_metadata_genre_assignments a "
          "JOIN suite_metadata_target_bindings b ";
    const std::string sql =
        "SELECT g.genre_id,g.label_de,g.label_en,g.known,COUNT(DISTINCT b.metadata_target_id),"
        "COUNT(DISTINCT CASE WHEN a.assignment_state IN('active','unknown','missing') THEN b.metadata_target_id END),"
        "COUNT(DISTINCT CASE WHEN a.assignment_state='stale' THEN b.metadata_target_id END),"
        "COUNT(DISTINCT CASE WHEN a.assignment_state='conflict' THEN b.metadata_target_id END),"
        "GROUP_CONCAT(DISTINCT a.source_kind) " +
        groupingJoin +
        "ON b.metadata_target_id=a.metadata_target_id "
        "AND a.backend_id=b.backend_id AND a.target_type=b.target_type "
        "JOIN suite_metadata_genres g ON g.genre_id=a.genre_id "
        "WHERE b.backend_id=? AND b.target_type=? AND b.lifecycle_state='active'" +
        effectiveRecordingGenreJoin +
        timePredicate +
        "GROUP BY g.genre_id,g.label_de,g.label_en,g.known "
        "ORDER BY CASE WHEN g.genre_id='unclassified' THEN 1 ELSE 0 END,g.label_de,g.genre_id;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK) return result;
    bindText(statement, 1, result.backendId);
    bindText(statement, 2, targetType);
    if (targetType == "program-event")
    {
        sqlite3_bind_int64(statement, 3, fromTime);
        sqlite3_bind_int64(statement, 4, untilTime);
    }
    while (sqlite3_step(statement) == SQLITE_ROW)
    {
        GenreOverviewEntry entry;
        entry.genreId = columnText(statement, 0);
        entry.labelDe = columnText(statement, 1);
        entry.labelEn = columnText(statement, 2);
        entry.label = locale.rfind("en", 0) == 0 ? entry.labelEn : entry.labelDe;
        entry.known = sqlite3_column_int(statement, 3) != 0;
        entry.itemCount = sqlite3_column_int(statement, 4);
        entry.activeCount = sqlite3_column_int(statement, 5);
        entry.staleCount = sqlite3_column_int(statement, 6);
        entry.conflictCount = sqlite3_column_int(statement, 7);
        entry.sources = splitCommaList(columnText(statement, 8));
        result.genres.push_back(std::move(entry));
    }
    sqlite3_finalize(statement);
    return result;
}

GenreEpgBrowseOverview GenreIndexRepository::epgBrowseOverview(
    const std::string& backendId,
    std::int64_t fromTime,
    std::int64_t untilTime,
    const std::string& locale) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    GenreEpgBrowseOverview result;
    result.backendId = normalizeBackendId(backendId);
    result.fromTime = fromTime;
    result.untilTime = untilTime;
    if (!ensureSchemaLocked() || untilTime <= fromTime) return result;

    std::map<std::string, int> counts;
    sqlite3_stmt* countStatement = nullptr;
    const char* countSql =
        "SELECT a.genre_id,COUNT(DISTINCT b.metadata_target_id) "
        "FROM suite_metadata_genre_assignments a "
        "JOIN suite_metadata_target_bindings b ON b.metadata_target_id=a.metadata_target_id "
        "AND a.backend_id=b.backend_id AND a.target_type=b.target_type "
        "JOIN epg_events e ON e.backend_id=b.backend_id "
        "AND e.channel_id=b.channel_id AND e.event_id=b.native_id "
        "WHERE b.backend_id=? AND b.target_type='program-event' "
        "AND b.lifecycle_state='active' "
        "AND a.source_kind='epg-browse-content-class' "
        "AND a.assignment_state='active' "
        "AND b.end_time>? AND b.start_time<? "
        "GROUP BY a.genre_id;";
    if (sqlite3_prepare_v2(
            database_.handle(),
            countSql,
            -1,
            &countStatement,
            nullptr) == SQLITE_OK)
    {
        bindText(countStatement, 1, result.backendId);
        sqlite3_bind_int64(countStatement, 2, fromTime);
        sqlite3_bind_int64(countStatement, 3, untilTime);
        while (sqlite3_step(countStatement) == SQLITE_ROW)
        {
            counts[columnText(countStatement, 0)] =
                sqlite3_column_int(countStatement, 1);
        }
    }
    sqlite3_finalize(countStatement);

    const bool english = locale.rfind("en", 0) == 0;
    const std::vector<std::string> categoryIds = {
        "movie",
        "series",
        "documentary",
        "sports"
    };
    CanonicalGenreRegistry registry;
    for (const std::string& categoryId : categoryIds)
    {
        const CanonicalGenre genre = registry.find(categoryId);
        GenreBrowseCategory category;
        category.id = categoryId;
        category.labelDe = categoryId == "movie" ? "Film" : genre.labelDe;
        category.labelEn = genre.labelEn;
        category.label = english ? category.labelEn : category.labelDe;
        category.itemCount = counts[categoryId];
        result.distinctItemCount += category.itemCount;
        result.assignmentCount += category.itemCount;
        result.categories.push_back(std::move(category));
    }

    sqlite3_stmt* childStatement = nullptr;
    const char* childSql =
        "SELECT g.genre_id,g.label_de,g.label_en,"
        "COUNT(DISTINCT b.metadata_target_id) "
        "FROM suite_metadata_genre_assignments c "
        "JOIN suite_metadata_target_bindings b "
        "ON b.metadata_target_id=c.metadata_target_id "
        "AND c.backend_id=b.backend_id AND c.target_type=b.target_type "
        "JOIN epg_events e ON e.backend_id=b.backend_id "
        "AND e.channel_id=b.channel_id AND e.event_id=b.native_id "
        "JOIN suite_metadata_genre_assignments a "
        "ON a.metadata_target_id=b.metadata_target_id "
        "JOIN suite_metadata_genres g ON g.genre_id=a.genre_id "
        "WHERE b.backend_id=? AND b.target_type='program-event' "
        "AND b.lifecycle_state='active' "
        "AND c.source_kind='epg-browse-content-class' "
        "AND c.assignment_state='active' AND c.genre_id='movie' "
        "AND a.provider_id='tvscraper' "
        "AND a.source_kind='scraper-metadata' "
        "AND a.assignment_state IN('active','unknown','conflict') "
        "AND a.genre_id IN("
        "'action','adventure','animation','drama','family','fantasy',"
        "'history','horror','disaster','comedy','war','crime','musical',"
        "'mystery','romance','science-fiction','thriller','western') "
        "AND b.end_time>? AND b.start_time<? "
        "GROUP BY g.genre_id,g.label_de,g.label_en "
        "HAVING COUNT(DISTINCT b.metadata_target_id)>0 "
        "ORDER BY g.label_de,g.genre_id;";
    if (sqlite3_prepare_v2(
            database_.handle(),
            childSql,
            -1,
            &childStatement,
            nullptr) == SQLITE_OK)
    {
        bindText(childStatement, 1, result.backendId);
        sqlite3_bind_int64(childStatement, 2, fromTime);
        sqlite3_bind_int64(childStatement, 3, untilTime);
        while (sqlite3_step(childStatement) == SQLITE_ROW)
        {
            GenreBrowseCategory child;
            child.id = columnText(childStatement, 0);
            child.labelDe = columnText(childStatement, 1);
            child.labelEn = columnText(childStatement, 2);
            child.label = english ? child.labelEn : child.labelDe;
            child.itemCount = sqlite3_column_int(childStatement, 3);
            result.categories.front().children.push_back(std::move(child));
        }
    }
    sqlite3_finalize(childStatement);
    return result;
}

GenreRecordingPage GenreIndexRepository::recordingsByGenre(
    const std::string& backendId,
    const std::string& genreId,
    int limit,
    int offset) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    GenreRecordingPage page;
    page.backendId = normalizeBackendId(backendId);
    page.genreId = genreId;
    page.limit = boundedLimit(limit);
    page.offset = boundedOffset(offset);
    if (!ensureSchemaLocked()) return page;

    const std::string effectiveRecordingGenrePredicate =
        " AND NOT (a.source_kind='recording-metadata' AND EXISTS ("
        "SELECT 1 FROM suite_metadata_assignments ma "
        "WHERE ma.metadata_target_id=b.metadata_target_id "
        "AND ma.assignment_state='selected' "
        "AND ma.manual_assignment=1 "
        "AND ma.relationship_locked=1)) ";

    const std::string membershipSql =
        "FROM suite_metadata_genre_assignments a "
        "JOIN suite_metadata_target_bindings b ON b.metadata_target_id=a.metadata_target_id "
        "AND a.backend_id=b.backend_id AND a.target_type=b.target_type "
        "JOIN vdr_recording_cache c ON c.backend_id=b.backend_id AND c.cache_key=b.resource_key "
        "WHERE b.backend_id=? AND b.target_type='recording' AND b.lifecycle_state='active' AND a.genre_id=?" +
        effectiveRecordingGenrePredicate;
    const std::string countSql =
        "SELECT COUNT(DISTINCT b.metadata_target_id) " + membershipSql + ";";
    sqlite3_stmt* count = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), countSql.c_str(), -1, &count, nullptr) == SQLITE_OK)
    {
        bindText(count, 1, page.backendId);
        bindText(count, 2, genreId);
        if (sqlite3_step(count) == SQLITE_ROW) page.totalCount = sqlite3_column_int(count, 0);
    }
    sqlite3_finalize(count);

    // Keep the large recording metadata payload out of the membership sort.
    // The target ID breaks otherwise unspecified equal-title/time ties in
    // both the page selection and projection, without changing primary order.
    // Current caches persist the duration provenance. Older test/cache
    // schemas without it retain the conservative unknown-duration fallback.
    const bool hasDurationKnown = sqlite3_table_column_metadata(
        database_.handle(), nullptr, "vdr_recording_cache",
        "recording_duration_known", nullptr, nullptr, nullptr, nullptr, nullptr) == SQLITE_OK;
    const std::string durationKnownColumn = hasDurationKnown ?
        "c.recording_duration_known" : "0";
    const std::string sql =
        "WITH page_targets AS ("
        "SELECT b.metadata_target_id,b.backend_id,b.resource_key " +
        membershipSql +
        "GROUP BY b.metadata_target_id "
        "ORDER BY CAST(c.start_time AS INTEGER) DESC,c.title,c.cache_key,b.metadata_target_id LIMIT ? OFFSET ?) "
        "SELECT c.recording_id,c.backend_id,c.backend_native_id,b.resource_key,c.title,c.path,c.start_time,c.duration_seconds,c.size_mb,c.metadata_payload,"
        "(SELECT GROUP_CONCAT(DISTINCT a2.genre_id) FROM suite_metadata_genre_assignments a2 "
        "WHERE a2.metadata_target_id=b.metadata_target_id "
        "AND NOT (a2.source_kind='recording-metadata' AND EXISTS ("
        "SELECT 1 FROM suite_metadata_assignments ma2 "
        "WHERE ma2.metadata_target_id=b.metadata_target_id "
        "AND ma2.assignment_state='selected' "
        "AND ma2.manual_assignment=1 "
        "AND ma2.relationship_locked=1))), " + durationKnownColumn + " "
        "FROM page_targets b "
        "JOIN vdr_recording_cache c ON c.backend_id=b.backend_id AND c.cache_key=b.resource_key "
        "ORDER BY CAST(c.start_time AS INTEGER) DESC,c.title,c.cache_key,b.metadata_target_id;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK) return page;
    bindText(statement, 1, page.backendId);
    bindText(statement, 2, genreId);
    sqlite3_bind_int(statement, 3, page.limit);
    sqlite3_bind_int(statement, 4, page.offset);
    while (sqlite3_step(statement) == SQLITE_ROW)
    {
        GenreRecordingItem item;
        item.id = columnText(statement, 0);
        item.backendId = columnText(statement, 1);
        item.backendNativeId = columnText(statement, 2);
        item.resourceKey = columnText(statement, 3);
        item.title = columnText(statement, 4);
        item.path = columnText(statement, 5);
        item.startTime = columnText(statement, 6);
        item.durationSeconds = sqlite3_column_int(statement, 7);
        item.sizeMb = sqlite3_column_int64(statement, 8);
        item.metadataPayload = columnText(statement, 9);
        item.genreIds = splitCommaList(columnText(statement, 10));
        item.recordingDurationKnown = sqlite3_column_int(statement, 11) != 0;
        page.recordings.push_back(std::move(item));
    }
    sqlite3_finalize(statement);

    populateRecordingCardSummariesLocked(page);
    return page;
}

GenreRecordingPage GenreIndexRepository::recordingCards(
    const std::string& backendId,
    const std::vector<std::string>& nativeIds) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    GenreRecordingPage page;
    page.backendId = normalizeBackendId(backendId);
    if (backendId.empty() || nativeIds.empty() || nativeIds.size() > 100U ||
        !ensureSchemaLocked()) return page;

    // The caller already selected the page/order in the canonical recording
    // query. Read only its current cache keys and effective Genre membership.
    // No second catalog scan, metadata resolver or per-recording query.
    std::string sql =
        "SELECT c.recording_id,c.backend_id,c.backend_native_id,c.cache_key,c.title,c.path,"
        "c.start_time,c.duration_seconds,c.size_mb,"
        "(SELECT GROUP_CONCAT(DISTINCT a.genre_id) FROM suite_metadata_target_bindings b "
        "JOIN suite_metadata_genre_assignments a ON a.metadata_target_id=b.metadata_target_id "
        "WHERE b.backend_id=c.backend_id AND b.resource_key=c.cache_key "
        "AND b.target_type='recording' AND b.lifecycle_state='active' "
        "AND NOT (a.source_kind='recording-metadata' AND EXISTS ("
        "SELECT 1 FROM suite_metadata_assignments ma "
        "WHERE ma.metadata_target_id=b.metadata_target_id AND ma.assignment_state='selected' "
        "AND ma.manual_assignment=1 AND ma.relationship_locked=1))) "
        "FROM vdr_recording_cache c WHERE c.backend_id=? AND c.backend_native_id IN (";
    for (std::size_t i = 0; i < nativeIds.size(); ++i)
        sql += i == 0 ? "?" : ",?";
    sql += ");";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK)
        return page;
    bindText(statement, 1, page.backendId);
    for (std::size_t i = 0; i < nativeIds.size(); ++i)
        bindText(statement, static_cast<int>(i) + 2, nativeIds[i]);
    while (sqlite3_step(statement) == SQLITE_ROW)
    {
        GenreRecordingItem item;
        item.id = columnText(statement, 0);
        item.backendId = columnText(statement, 1);
        item.backendNativeId = columnText(statement, 2);
        item.resourceKey = columnText(statement, 3);
        item.title = columnText(statement, 4);
        item.path = columnText(statement, 5);
        item.startTime = columnText(statement, 6);
        item.durationSeconds = sqlite3_column_int(statement, 7);
        item.sizeMb = sqlite3_column_int64(statement, 8);
        item.genreIds = splitCommaList(columnText(statement, 9));
        page.recordings.push_back(std::move(item));
    }
    sqlite3_finalize(statement);
    page.totalCount = static_cast<int>(page.recordings.size());
    populateRecordingCardSummariesLocked(page);
    return page;
}

bool GenreIndexRepository::movieCollectionPage(const std::string& backendId,
    const std::string& provider, long long collectionId, int limit, int offset,
    GenreRecordingPage& page) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    page = {};
    page.backendId = backendId;
    page.limit = limit;
    page.offset = offset;
    if (backendId.empty() || provider.empty() || collectionId <= 0 ||
        limit < 1 || limit > 100 || offset < 0 || !ensureSchemaLocked())
        return false;
    // Query only this native group; current cache membership and the existing
    // locked manual-assignment precedence determine the eligible recordings.
    const char* sql =
        "SELECT c.backend_native_id FROM vdr_recording_cache c "
        "JOIN vdr_recording_native_metadata n ON n.backend_id=c.backend_id "
        "AND n.recording_key=c.cache_key AND n.backend_native_id=c.backend_native_id "
        "WHERE c.backend_id=? AND n.provider=? AND n.collection_id=? "
        "AND n.media_type='movie' AND n.content_state='found' AND n.collection_name<>'' "
        "AND NOT EXISTS (SELECT 1 FROM suite_metadata_target_bindings b "
        "JOIN suite_metadata_assignments ma ON ma.metadata_target_id=b.metadata_target_id "
        "WHERE b.backend_id=n.backend_id AND b.target_type='recording' AND b.resource_key=n.recording_key "
        "AND ma.assignment_state='selected' AND ma.manual_assignment=1 AND ma.relationship_locked=1) "
        "ORDER BY CASE WHEN n.release_date='' THEN 1 ELSE 0 END,n.release_date,c.start_time,c.backend_native_id;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql, -1, &statement, nullptr) != SQLITE_OK)
        return false;
    bindText(statement, 1, backendId);
    bindText(statement, 2, provider);
    sqlite3_bind_int64(statement, 3, collectionId);
    std::vector<std::string> ids;
    int step = SQLITE_DONE;
    int total = 0;
    while ((step = sqlite3_step(statement)) == SQLITE_ROW)
    {
        if (total >= offset && ids.size() < static_cast<std::size_t>(limit))
            ids.push_back(columnText(statement, 0));
        ++total;
    }
    sqlite3_finalize(statement);
    if (step != SQLITE_DONE) return false;
    const auto selected = recordingCards(backendId, ids);
    for (const auto& id : ids)
    {
        const auto row = std::find_if(selected.recordings.begin(), selected.recordings.end(),
            [&](const auto& item) { return item.backendNativeId == id; });
        if (row == selected.recordings.end() || row->movieCollectionId != collectionId ||
            row->seriesProvider != provider)
            return false; // membership changed during the read; do not mix groups
        page.recordings.push_back(*row);
    }
    page.totalCount = total;
    return true;
}

void GenreIndexRepository::populateRecordingCardSummariesLocked(GenreRecordingPage& page) const
{
    // One cache-only summary query for the page, without descriptions/cast/images.
    // Older/partial schemas keep the existing recording fallback.
    if (page.recordings.empty()) return;
    // Old cache schemas may lack collection facts. Preserve their existing
    // card/artwork reads rather than failing the entire summary query.
    const bool hasCollection = sqlite3_table_column_metadata(database_.handle(), nullptr,
        "vdr_recording_native_metadata", "collection_id", nullptr, nullptr, nullptr, nullptr, nullptr) == SQLITE_OK &&
        sqlite3_table_column_metadata(database_.handle(), nullptr,
        "vdr_recording_native_metadata", "collection_name", nullptr, nullptr, nullptr, nullptr, nullptr) == SQLITE_OK;
    std::string summarySql =
        "SELECT n.backend_native_id,n.title,n.provider,n.provider_id,"
        "n.season_number,n.episode_number,n.episode_name,"
        "n.preferred_artwork_path<>'',"
        "(SELECT a.ordinal FROM vdr_recording_native_artwork a "
        "WHERE a.backend_id=n.backend_id AND a.recording_key=n.recording_key "
        "AND a.orientation='portrait' AND a.path<>'' ORDER BY a.ordinal LIMIT 1),n.media_type,"
        "NOT EXISTS (SELECT 1 FROM suite_metadata_target_bindings b "
        "JOIN suite_metadata_assignments ma ON ma.metadata_target_id=b.metadata_target_id "
        "WHERE b.backend_id=n.backend_id AND b.target_type='recording' AND b.resource_key=n.recording_key "
        "AND ma.assignment_state='selected' AND ma.manual_assignment=1 AND ma.relationship_locked=1), "
        "COALESCE(p.path,n.preferred_artwork_path), "
        "COALESCE(p.width,n.preferred_artwork_width), COALESCE(p.height,n.preferred_artwork_height) " +
        std::string(hasCollection ? ",n.collection_id,n.collection_name " : ",0,'' ") +
        "FROM vdr_recording_native_metadata n LEFT JOIN vdr_recording_native_artwork p "
        "ON p.backend_id=n.backend_id AND p.recording_key=n.recording_key AND p.ordinal=("
        "SELECT a.ordinal FROM vdr_recording_native_artwork a "
        "WHERE a.backend_id=n.backend_id AND a.recording_key=n.recording_key "
        "AND a.orientation='portrait' AND a.path<>'' ORDER BY a.ordinal LIMIT 1) "
        "WHERE n.backend_id=? "
        "AND n.content_state='found' "
        "AND n.backend_native_id IN (";
    for (std::size_t index = 0; index < page.recordings.size(); ++index)
        summarySql += index == 0 ? "?" : ",?";
    summarySql += ");";
    sqlite3_stmt* summary = nullptr;
    int prepared = sqlite3_prepare_v2(database_.handle(), summarySql.c_str(), -1, &summary, nullptr);
    if (prepared != SQLITE_OK)
    {
        // Older cache schemas have native series evidence but no image dimensions.
        // Preserve the existing summary and legacy artwork index; do not mint
        // a public artwork identity without its complete persisted evidence.
        sqlite3_finalize(summary);
        summary = nullptr;
        const std::string artworkColumns =
            "COALESCE(p.path,n.preferred_artwork_path), "
            "COALESCE(p.width,n.preferred_artwork_width), COALESCE(p.height,n.preferred_artwork_height)";
        const auto position = summarySql.find(artworkColumns);
        if (position != std::string::npos)
        {
            summarySql.replace(position, artworkColumns.size(), "'', 0, 0");
            prepared = sqlite3_prepare_v2(database_.handle(), summarySql.c_str(), -1, &summary, nullptr);
        }
    }
    if (prepared == SQLITE_OK)
    {
        bindText(summary, 1, page.backendId);
        for (std::size_t index = 0; index < page.recordings.size(); ++index)
            bindText(summary, static_cast<int>(index) + 2, page.recordings[index].backendNativeId);
        while (sqlite3_step(summary) == SQLITE_ROW)
        {
            const std::string nativeId = columnText(summary, 0);
            for (auto& item : page.recordings)
            {
                if (item.backendNativeId != nativeId) continue;
                const std::string mediaType = columnText(summary, 9);
                item.nativeCardMetadataAvailable = sqlite3_column_int(summary, 10) != 0;
                item.nativeCardMediaType = mediaType;
                item.seriesMetadataAvailable = mediaType == "series" || mediaType == "episode";
                item.seriesTitle = columnText(summary, 1);
                item.seriesProvider = columnText(summary, 2);
                item.seriesProviderId = sqlite3_column_int64(summary, 3);
                item.seasonNumber = sqlite3_column_int(summary, 4);
                item.episodeNumber = sqlite3_column_int(summary, 5);
                item.episodeName = columnText(summary, 6);
                item.seriesArtworkIndex = sqlite3_column_type(summary, 8) == SQLITE_NULL
                    ? -1 : sqlite3_column_int(summary, 8);
                item.seriesArtworkAvailable = sqlite3_column_int(summary, 7) != 0 ||
                    item.seriesArtworkIndex >= 0;
                item.cardArtworkPath = columnText(summary, 11);
                item.cardArtworkWidth = sqlite3_column_int(summary, 12);
                item.cardArtworkHeight = sqlite3_column_int(summary, 13);
                if (item.nativeCardMetadataAvailable && mediaType == "movie")
                {
                    item.movieCollectionId = sqlite3_column_int64(summary, 14);
                    item.movieCollectionName = columnText(summary, 15);
                }
            }
        }
    }
    sqlite3_finalize(summary);

    // Resolve only the page's native identities. Include legacy resource-key
    // aliases and cache-key matches, then retain the original effective-key
    // predicate (including the fallback for a missing/empty native ID).
    std::set<std::string> manualNativeIds;
    for (const auto& item : page.recordings)
        manualNativeIds.insert(item.backendNativeId);
    std::string manualSql = "WITH page_native_ids(native_id) AS (VALUES ";
    for (std::size_t index = 0; index < manualNativeIds.size(); ++index)
        manualSql += index == 0 ? "(?2)" : ",(?)";
    manualSql +=
        ") SELECT COALESCE(NULLIF(c.backend_native_id,''),v.resource_key),v.title,"
        "v.season_number,v.episode_number,v.media_type,v.poster_reference,v.revision "
        "FROM suite_metadata_manual_assignment_values v "
        "JOIN suite_metadata_assignments a ON a.metadata_assignment_id=v.metadata_assignment_id "
        "LEFT JOIN vdr_recording_cache c ON c.backend_id=v.backend_id AND c.cache_key=v.resource_key "
        "WHERE v.backend_id=?1 AND a.assignment_state='selected' "
        "AND a.manual_assignment=1 AND a.relationship_locked=1 "
        "AND v.resource_key IN ("
        "SELECT cache_key FROM vdr_recording_cache "
        "WHERE backend_id=?1 AND backend_native_id IN (SELECT native_id FROM page_native_ids) "
        "UNION SELECT native_id FROM page_native_ids) "
        "AND COALESCE(NULLIF(c.backend_native_id,''),v.resource_key) "
        "IN (SELECT native_id FROM page_native_ids);";
    sqlite3_stmt* manual = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), manualSql.c_str(), -1, &manual, nullptr) == SQLITE_OK)
    {
        bindText(manual, 1, page.backendId);
        int binding = 2;
        for (const auto& nativeId : manualNativeIds)
            bindText(manual, binding++, nativeId);
        while (sqlite3_step(manual) == SQLITE_ROW)
        {
            for (auto& item : page.recordings)
            {
                if (item.backendNativeId != columnText(manual, 0)) continue;
                const std::string mediaType = columnText(manual, 4);
                item.nativeCardMetadataAvailable = false;
                item.seriesMetadataAvailable = mediaType == "series" || mediaType == "episode";
                item.seriesTitle = columnText(manual, 1);
                item.seriesProvider = "manual";
                item.seriesProviderId = 0;
                item.movieCollectionId = 0;
                item.movieCollectionName.clear();
                const int manualSeasonNumber =
                    sqlite3_column_int(manual, 2);
                const int manualEpisodeNumber =
                    sqlite3_column_int(manual, 3);

                if (mediaType == "episode")
                {
                    item.seasonNumber = manualSeasonNumber;
                    item.episodeNumber = manualEpisodeNumber;
                    item.episodeName = item.seriesTitle;
                }
                else if (mediaType == "series")
                {
                    // A manual Series relationship owns presentation and
                    // Series identity, not a previously known episode
                    // hierarchy.  Zero values must never erase native
                    // season/episode evidence.
                    if (item.seasonNumber <= 0 &&
                        manualSeasonNumber > 0)
                    {
                        item.seasonNumber = manualSeasonNumber;
                    }

                    if (item.episodeNumber <= 0 &&
                        manualEpisodeNumber > 0)
                    {
                        item.episodeNumber = manualEpisodeNumber;
                    }
                }
                const std::string poster = columnText(manual, 5);
                const std::string normalizedPoster = std::filesystem::path(poster).lexically_normal().string();
                item.seriesArtworkAvailable = normalizedPoster.find(
                    "/var/cache/vdr-suite/recording-metadata/posters/") == 0;
                item.seriesArtworkIndex = -1;
                item.cardArtworkPath.clear();
                item.cardArtworkWidth = 0;
                item.cardArtworkHeight = 0;
                item.seriesManualRevision = sqlite3_column_int(manual, 6);
                item.manualCardPosterReference = poster;
            }
        }
    }
    sqlite3_finalize(manual);


    // One page-scoped SQLite batch read. This deliberately does not call the
    // hierarchy HTTP API per recording and therefore cannot reintroduce the
    // old Home metadata fanout.
    if (!page.recordings.empty())
    {
        std::string hierarchySql =
            "SELECT recording_key,group_type,season_number,group_label,"
            "sort_order,episode_start,episode_end,revision "
            "FROM recording_series_hierarchy_overrides "
            "WHERE backend_id=? AND recording_key IN (";

        for (std::size_t index = 0;
             index < page.recordings.size();
             ++index)
        {
            hierarchySql +=
                index == 0 ? "?" : ",?";
        }

        hierarchySql += ");";

        sqlite3_stmt* hierarchy = nullptr;

        if (sqlite3_prepare_v2(
                database_.handle(),
                hierarchySql.c_str(),
                -1,
                &hierarchy,
                nullptr) == SQLITE_OK)
        {
            bindText(
                hierarchy,
                1,
                page.backendId);

            for (std::size_t index = 0;
                 index < page.recordings.size();
                 ++index)
            {
                bindText(
                    hierarchy,
                    static_cast<int>(index) + 2,
                    page.recordings[index].resourceKey);
            }

            while (sqlite3_step(hierarchy) ==
                   SQLITE_ROW)
            {
                const std::string recordingKey =
                    columnText(hierarchy, 0);

                for (auto& item :
                     page.recordings)
                {
                    if (item.resourceKey !=
                        recordingKey)
                    {
                        continue;
                    }

                    item.seriesHierarchyOverrideAvailable =
                        true;

                    item.seriesHierarchyGroupType =
                        columnText(hierarchy, 1);

                    item.seriesHierarchySeasonNumber =
                        sqlite3_column_int(
                            hierarchy,
                            2);

                    item.seriesHierarchyGroupLabel =
                        columnText(hierarchy, 3);

                    item.seriesHierarchySortOrder =
                        sqlite3_column_int(
                            hierarchy,
                            4);

                    item.seriesHierarchyEpisodeStart =
                        sqlite3_column_int(
                            hierarchy,
                            5);

                    item.seriesHierarchyEpisodeEnd =
                        sqlite3_column_int(
                            hierarchy,
                            6);

                    item.seriesHierarchyRevision =
                        sqlite3_column_int(
                            hierarchy,
                            7);

                    break;
                }
            }
        }

        sqlite3_finalize(hierarchy);
    }
}

GenreEpgPage GenreIndexRepository::epgByGenre(
    const std::string& backendId,
    const std::string& genreId,
    std::int64_t fromTime,
    std::int64_t untilTime,
    int limit,
    int offset) const
{
    if (isEpgBrowseContentClass(genreId))
    {
        return epgByBrowse(
            backendId,
            genreId,
            "",
            fromTime,
            untilTime,
            limit,
            offset);
    }
    if (isFilmGenre(genreId))
    {
        return epgByBrowse(
            backendId,
            "movie",
            genreId,
            fromTime,
            untilTime,
            limit,
            offset);
    }

    GenreEpgPage page;
    page.backendId = normalizeBackendId(backendId);
    page.genreId = genreId;
    page.fromTime = fromTime;
    page.untilTime = untilTime;
    page.limit = boundedLimit(limit);
    page.offset = boundedOffset(offset);
    return page;
}

GenreEpgPage GenreIndexRepository::epgByBrowse(
    const std::string& backendId,
    const std::string& contentClass,
    const std::string& genreId,
    std::int64_t fromTime,
    std::int64_t untilTime,
    int limit,
    int offset) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    GenreEpgPage page;
    page.backendId = normalizeBackendId(backendId);
    page.contentClass = contentClass;
    page.genreId = genreId;
    page.fromTime = fromTime;
    page.untilTime = untilTime;
    page.limit = boundedLimit(limit);
    page.offset = boundedOffset(offset);
    if (!ensureSchemaLocked() ||
        untilTime <= fromTime ||
        !isEpgBrowseContentClass(contentClass) ||
        (!genreId.empty() &&
         (contentClass != "movie" || !isFilmGenre(genreId))))
    {
        return page;
    }

    const std::string genrePredicate = genreId.empty()
        ? std::string()
        : " AND EXISTS("
          "SELECT 1 FROM suite_metadata_genre_assignments g "
          "WHERE g.metadata_target_id=b.metadata_target_id "
          "AND g.genre_id=? "
          "AND g.provider_id='tvscraper' "
          "AND g.source_kind='scraper-metadata' "
          "AND g.assignment_state IN('active','unknown','conflict')) ";

    // Reuse the exact same membership predicate for count and page selection.
    // Assignment scope mirrors its canonical target binding and lets SQLite
    // use the existing backend/type/source/genre index.
    const std::string membershipSql =
        "FROM suite_metadata_genre_assignments c "
        "JOIN suite_metadata_target_bindings b "
        "ON b.metadata_target_id=c.metadata_target_id "
        "AND c.backend_id=b.backend_id AND c.target_type=b.target_type "
        "JOIN epg_events e ON e.backend_id=b.backend_id "
        "AND e.channel_id=b.channel_id AND e.event_id=b.native_id "
        "WHERE b.backend_id=? AND b.target_type='program-event' "
        "AND b.lifecycle_state='active' "
        "AND c.source_kind='epg-browse-content-class' "
        "AND c.assignment_state='active' AND c.genre_id=? "
        "AND b.end_time>? AND b.start_time<? " + genrePredicate;
    const std::string countSql =
        "SELECT COUNT(DISTINCT b.metadata_target_id) " + membershipSql + ";";
    sqlite3_stmt* count = nullptr;
    if (sqlite3_prepare_v2(
            database_.handle(),
            countSql.c_str(),
            -1,
            &count,
            nullptr) == SQLITE_OK)
    {
        bindText(count, 1, page.backendId);
        bindText(count, 2, contentClass);
        sqlite3_bind_int64(count, 3, fromTime);
        sqlite3_bind_int64(count, 4, untilTime);
        if (!genreId.empty()) bindText(count, 5, genreId);
        if (sqlite3_step(count) == SQLITE_ROW)
        {
            page.totalCount = sqlite3_column_int(count, 0);
        }
    }
    sqlite3_finalize(count);

    // Page lightweight identities first. Descriptions, artwork and the
    // correlated genre aggregation are projected only for the selected page.
    const std::string sql =
        "WITH page_targets AS ("
        "SELECT b.metadata_target_id,b.backend_id,b.channel_id,b.native_id,b.start_time " +
        membershipSql +
        "GROUP BY b.metadata_target_id "
        "ORDER BY b.start_time,e.channel_id,e.event_id LIMIT ? OFFSET ?) "
        "SELECT e.backend_id,e.channel_id,COALESCE(ch.name,''),"
        "e.event_id,e.title,e.subtitle,e.description,e.start_time,e.end_time,"
        "e.duration_seconds,"
        "CASE WHEN aw.path IS NOT NULL AND aw.path<>'' "
        "AND aw.width>0 AND aw.height>0 THEN 1 ELSE 0 END,"
        "COALESCE(aw.width,0),COALESCE(aw.height,0),"
        "(SELECT GROUP_CONCAT(DISTINCT a2.genre_id) "
        "FROM suite_metadata_genre_assignments a2 "
        "WHERE a2.metadata_target_id=b.metadata_target_id "
        "AND a2.source_kind NOT IN("
        "'scraper-media-type','epg-browse-content-class') "
        "AND a2.assignment_state IN('active','unknown','conflict')) "
        "FROM page_targets b "
        "JOIN epg_events e ON e.backend_id=b.backend_id "
        "AND e.channel_id=b.channel_id AND e.event_id=b.native_id "
        "LEFT JOIN vdr_channel_cache ch "
        "ON ch.backend_id=e.backend_id AND ch.channel_id=e.channel_id "
        "LEFT JOIN epg_event_artwork aw "
        "ON aw.backend_id=e.backend_id AND aw.channel_id=e.channel_id "
        "AND aw.event_id=e.event_id "
        "ORDER BY b.start_time,e.channel_id,e.event_id;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(
            database_.handle(),
            sql.c_str(),
            -1,
            &statement,
            nullptr) != SQLITE_OK)
    {
        return page;
    }

    int binding = 1;
    bindText(statement, binding++, page.backendId);
    bindText(statement, binding++, contentClass);
    sqlite3_bind_int64(statement, binding++, fromTime);
    sqlite3_bind_int64(statement, binding++, untilTime);
    if (!genreId.empty()) bindText(statement, binding++, genreId);
    sqlite3_bind_int(statement, binding++, page.limit);
    sqlite3_bind_int(statement, binding, page.offset);

    while (sqlite3_step(statement) == SQLITE_ROW)
    {
        GenreEpgItem item;
        item.backendId = columnText(statement, 0);
        item.channelId = columnText(statement, 1);
        item.channelName = columnText(statement, 2);
        item.eventId = columnText(statement, 3);
        item.title = columnText(statement, 4);
        item.subtitle = columnText(statement, 5);
        item.description = columnText(statement, 6);
        item.contentClass = contentClass;
        item.startTime = std::stoll(
            columnText(statement, 7).empty()
                ? "0"
                : columnText(statement, 7));
        item.endTime = std::stoll(
            columnText(statement, 8).empty()
                ? "0"
                : columnText(statement, 8));
        item.durationSeconds = sqlite3_column_int(statement, 9);
        item.artworkAvailable = sqlite3_column_int(statement, 10) != 0;
        item.artworkWidth = sqlite3_column_int(statement, 11);
        item.artworkHeight = sqlite3_column_int(statement, 12);
        item.genreIds = splitCommaList(columnText(statement, 13));
        page.events.push_back(std::move(item));
    }
    sqlite3_finalize(statement);
    return page;
}

std::vector<GenreEpgRefreshCandidate> GenreIndexRepository::epgRefreshCandidates(
    const std::string& backendId,
    std::int64_t fromTime,
    std::int64_t untilTime,
    const std::string& providerId,
    std::int64_t freshAfterEpoch,
    int limit,
    bool* querySucceeded) const
{
    if (querySucceeded) *querySucceeded = false;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    std::vector<GenreEpgRefreshCandidate> candidates;
    if (!ensureSchemaLocked() || untilTime <= fromTime) return candidates;

    const int boundedCandidateLimit = std::max(1, std::min(limit, 64));

    // Current epoch seconds are stored as ten decimal digits. Keep the CAST
    // fallback for synthetic or legacy windows that use another width.
    const bool useTenDigitEpochFastPath =
        fromTime >= 1000000000LL &&
        fromTime <= 9999999999LL &&
        untilTime >= 1000000000LL &&
        untilTime <= 9999999999LL;

    const char* timePredicate = useTenDigitEpochFastPath
        ? "AND length(e.end_time)=10 AND length(e.start_time)=10 "
          "AND e.end_time NOT GLOB '*[^0-9]*' "
          "AND e.start_time NOT GLOB '*[^0-9]*' "
          "AND e.end_time>? AND e.start_time<? "
        : "AND CAST(e.end_time AS INTEGER)>? AND CAST(e.start_time AS INTEGER)<? ";
    const char* startOrder = useTenDigitEpochFastPath
        ? "e.start_time"
        : "CAST(e.start_time AS INTEGER)";

    std::string sql =
        "SELECT e.backend_id,e.channel_id,e.event_id,e.title,e.subtitle,e.description,e.start_time,e.end_time,e.duration_seconds,e.content_descriptors "
        "FROM epg_events e WHERE e.backend_id=? ";
    sql += timePredicate;
    sql +=
        "AND NOT EXISTS(SELECT 1 FROM suite_metadata_target_bindings b "
        "JOIN suite_metadata_genre_assignments a ON a.metadata_target_id=b.metadata_target_id "
        "WHERE b.backend_id=e.backend_id AND b.target_type='program-event' "
        "AND b.channel_id=e.channel_id AND b.native_id=e.event_id AND a.provider_id=? AND a.observed_at>=?) "
        "ORDER BY CASE WHEN EXISTS("
        "SELECT 1 FROM suite_metadata_target_bindings pb "
        "JOIN suite_metadata_genre_assignments pa ON pa.metadata_target_id=pb.metadata_target_id "
        "WHERE pb.backend_id=e.backend_id AND pb.target_type='program-event' "
        "AND pb.channel_id=e.channel_id AND pb.native_id=e.event_id "
        "AND pa.provider_id='tvscraper-media-type' "
        "AND pa.source_kind='scraper-media-type' "
        "AND pa.assignment_state IN('active','unknown','conflict')) "
        "THEN 0 ELSE 1 END,";
    sql += startOrder;
    sql += ",e.channel_id,e.event_id LIMIT ?;";

    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(
            database_.handle(),
            sql.c_str(),
            -1,
            &statement,
            nullptr) != SQLITE_OK)
    {
        return candidates;
    }
    bindText(statement, 1, normalizeBackendId(backendId));
    sqlite3_bind_int64(statement, 2, fromTime);
    sqlite3_bind_int64(statement, 3, untilTime);
    bindText(statement, 4, providerIdFor(providerId, "vdr-epg"));
    sqlite3_bind_int64(statement, 5, freshAfterEpoch);
    sqlite3_bind_int(statement, 6, boundedCandidateLimit);
    int rc;
    while ((rc = sqlite3_step(statement)) == SQLITE_ROW)
    {
        GenreEpgRefreshCandidate candidate;
        candidate.backendId = columnText(statement, 0);
        candidate.channelId = columnText(statement, 1);
        candidate.eventId = columnText(statement, 2);
        candidate.title = columnText(statement, 3);
        candidate.subtitle = columnText(statement, 4);
        candidate.description = columnText(statement, 5);
        candidate.startTime = columnText(statement, 6);
        candidate.endTime = columnText(statement, 7);
        candidate.durationSeconds = sqlite3_column_int(statement, 8);
        candidate.contentDescriptors = splitLines(columnText(statement, 9));
        candidates.push_back(std::move(candidate));
    }
    sqlite3_finalize(statement);
    if (querySucceeded) *querySucceeded = rc == SQLITE_DONE;
    return candidates;
}

bool GenreIndexRepository::nextEpgRefreshEpoch(
    const std::string& backendId,
    std::int64_t fromTime,
    std::int64_t untilTime,
    const std::string& providerId,
    std::int64_t freshnessSeconds,
    std::int64_t& nextEpoch) const
{
    nextEpoch = 0;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!ensureSchemaLocked() || untilTime <= fromTime || freshnessSeconds < 0)
        return false;

    const bool tenDigit = fromTime >= 1000000000LL &&
        fromTime <= 9999999999LL && untilTime <= 9999999999LL;
    // Keep the candidate predicate's malformed-epoch exclusion even for
    // future events entering the moving window.
    const std::string validTimes = tenDigit
        ? "AND length(e.end_time)=10 AND length(e.start_time)=10 "
          "AND e.end_time NOT GLOB '*[^0-9]*' "
          "AND e.start_time NOT GLOB '*[^0-9]*' AND e.end_time>? "
        : "AND CAST(e.end_time AS INTEGER)>? ";
    const std::string sql =
        "WITH next_due AS (SELECT CAST(e.end_time AS INTEGER) AS event_end,"
        "MAX(?,CAST(e.start_time AS INTEGER)-?+1,"
        "COALESCE((SELECT MAX(a.observed_at)+?+1 "
        "FROM suite_metadata_target_bindings b "
        "JOIN suite_metadata_genre_assignments a ON a.metadata_target_id=b.metadata_target_id "
        "WHERE b.backend_id=e.backend_id AND b.target_type='program-event' "
        "AND b.channel_id=e.channel_id AND b.native_id=e.event_id AND a.provider_id=?),?)) AS due "
        "FROM epg_events e WHERE e.backend_id=? " + validTimes +
        ") SELECT MIN(due) FROM next_due WHERE due<event_end;";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(database_.handle(), sql.c_str(), -1,
            &statement, nullptr) != SQLITE_OK)
        return false;
    sqlite3_bind_int64(statement, 1, fromTime);
    sqlite3_bind_int64(statement, 2, untilTime - fromTime);
    sqlite3_bind_int64(statement, 3, freshnessSeconds);
    bindText(statement, 4, providerIdFor(providerId, "vdr-epg"));
    sqlite3_bind_int64(statement, 5, fromTime);
    bindText(statement, 6, normalizeBackendId(backendId));
    sqlite3_bind_int64(statement, 7, fromTime);
    int rc = sqlite3_step(statement);
    if (rc == SQLITE_ROW)
    {
        if (sqlite3_column_type(statement, 0) != SQLITE_NULL)
            nextEpoch = sqlite3_column_int64(statement, 0);
        rc = sqlite3_step(statement);
    }
    const bool ok = rc == SQLITE_DONE;
    sqlite3_finalize(statement);
    return ok;
}

bool GenreIndexRepository::genreExists(const std::string& genreId) const
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!ensureSchemaLocked()) return false;
    sqlite3_stmt* statement = nullptr;
    const char* sql = "SELECT 1 FROM suite_metadata_genres WHERE genre_id=? LIMIT 1;";
    if (sqlite3_prepare_v2(database_.handle(), sql, -1, &statement, nullptr) != SQLITE_OK) return false;
    bindText(statement, 1, genreId);
    const bool exists = sqlite3_step(statement) == SQLITE_ROW;
    sqlite3_finalize(statement);
    return exists;
}
