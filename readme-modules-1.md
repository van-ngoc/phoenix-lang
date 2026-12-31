
Dans phxc/Engine


* Engine.GenerationBigDataAI in GenerationBigDataAI.phx (gros dossiers & bases de données de 100 Go à 1+ To / 1+ Po)

. Échelles & cibles : 

    tier_small(),
    
    tier_hundred_gb(),
    
    tier_terabyte(),
    
    tier_petabyte(),
    
    scale_tier(target_gb),
    
    target_synthetic(),
    
    target_db_augment(),
    
    target_corpus_transform().


. Streaming shardé & volume : 

    output_shards_gb(target_gb, shard_gb), 
    
    can_emit_chunk(chunk_mb, disk_free_gb, 
    
    buffer_free_mb),
    
    estimated_tokens_billions(target_gb, bytes_per_token), 
    
    shard_gen_eta_sec(target_gb, write_mb_s, gen_mb_s).


. Filtrage, ancrage RAG, reprise & cluster : 


    dedup_filter_kept_gb(generated_gb, dup_rate_milli), 
    
    rag_grounded_passes(index_shards, workers), 
    
    checkpoint_shard_needed(written_gb, last_ckpt_gb, interval_gb), 
    
    cluster_gen_nodes(target_gb, gb_per_node_hour, deadline_hours).
    
    
    
----------


* Engine.CalculIntensifBigData in CalculIntensifBigData.phx for HPC and scientific computation over large directories and databases (100 Go to 1+ To / 1+ Po):

  
. Échelles & modes distribués : 

    tier_small(), tier_hundred_gb(), 
    
    tier_terabyte(), tier_petabyte(), 
    
    scale_tier(dataset_gb), 
    
    mode_out_of_core(), 
    
    mode_mpi_distributed(), 
    
    mode_gpu_cluster().

  
. Partitionnement & calcul out-of-core : 
    
    distributed_blocks_gb(dataset_gb, block_gb), 
    
    out_of_core_passes(dataset_gb, ram_cache_gb), 
    
    can_fit_cluster_ram(dataset_gb, nodes, 
    
    ram_per_node_gb, replication), 
    
    optimal_block_mb(ram_free_mb, streams).

  
. I/O parallèle, réseau MPI & recouvrement : 

    parallel_io_eta_sec(dataset_gb, ost_count, mb_per_ost_s), 
    
    mpi_allreduce_ms(payload_mb, nodes, link_gbps), 
    
    compute_to_io_overlap_milli(compute_ms, io_ms).

  
. Formats scientifiques, DB & budget FLOPs : 

    hdf5_chunks_count(dataset_gb, chunk_mb), 
    
    db_parallel_workers(dataset_gb, min_gb_per_worker, max_workers), 
    
    checkpoint_overhead_milli(compute_sec, ckpt_sec), 
    
    total_tflops_budget(dataset_gb, flops_per_byte).
    
    
-------------------


* Engine.TraitementBigDataAI in TraitementBigDataAI.phx (gros dossiers & bases de données de 100 Go à 1+ To / 1+ Po) :

  
. Échelles : 
    
    tier_small(), 
    
    tier_hundred_gb(), 
    
    tier_terabyte(), 
    
    tier_petabyte(), 
    
    one_tb_gb() (1000 Go), 
    
    one_pb_gb() (1000000 Go), 
    
    scale_tier(dataset_gb).

  
. Streaming out-of-core & sharding : 
    
    shard_count_gb(dataset_gb, shard_gb), 
    
    can_stream_out_of_core(chunk_mb, ram_free_mb, 
    
    safety_margin_mb), recommended_chunk_mb(ram_free_mb, workers), 
    
    db_pages_needed(dataset_gb, page_mb), 
    
    index_shards_for_vectors(num_vectors_millions, max_vectors_per_shard_m).

  
. I/O, reprise & cluster : 
    
    io_eta_sec(dataset_gb, bandwidth_mb_s), 
    
    checkpoint_needed(processed_gb, last_ckpt_gb, interval_gb), 
    
    dedup_savings_gb(raw_gb, dedup_ratio_milli), 
    
    cluster_nodes_needed(dataset_gb, node_cap_gb, replication).



----------------


* Engine.DatabaseBigData in DatabaseBigData.phx (gros dossiers & bases de données de 100 Go à 1+ To / 1+ Po) :

  
. Échelles & moteurs distribués : 
    
    tier_small(), 
    
    tier_hundred_gb(), 
    
    tier_terabyte(), 
    
    tier_petabyte(), 
    
    scale_tier(db_gb), 
    
    engine_lsm_kv(), 
    
    engine_columnar_lake(), 
    
    engine_distributed_sql().

  
. Sharding, quorum & LSM/Bloom : 
    
    shard_count_gb(db_gb, shard_gb), 
    
    quorum_size(replication_factor), 
    
    is_quorum_met(acks, replication_factor), 
    
    lsm_compaction_needed(l0_sstables, max_l0, 
    
    space_amp_milli, max_amp_milli), 
    
    bloom_filter_mb(keys_millions, bits_per_key).

  
. Pruning, scan colonnaire & sauvegarde : 
    
    partition_pruned_gb(total_gb, 
    
    kept_partitions, total_partitions), 
    
    columnar_scan_gb(total_gb, selected_cols, 
    
    total_cols, compression_ratio_milli), 
    
    distributed_scan_eta_sec(scan_gb, nodes, node_bw_mb_s),
    
    backup_shards_needed(db_gb, snapshot_gb).
    
    
    
----------------


* module SQLBigData in SQLBigData.phx to explicitly support large directories and databases from 100 Go to 1+ To / 1+ Po:

  
. Échelles & paliers : 
    
    tier_small(), 
    
    tier_hundred_gb(), 
    
    tier_terabyte(), 
    
    tier_petabyte(), 
    
    scale_tier(dataset_gb).

  
. Gros dossiers Parquet/Lakehouse & checkpoints : 
    
    folder_parquet_files_count(folder_gb, 
    
    file_mb), checkpoint_query_needed(scanned_gb, 
    
    last_ckpt_gb, interval_gb).

  
. Optimiseur SQL distribué : 
    
    choose_join_strategy(...), 
    
    predicate_pushdown_gain_milli(...), 
    
    partition_pruning_gb(...), 
        
    column_projection_gb(...), 
    
    effective_scan_gb(...), 
    
    shuffle_partitions(...), 
    
    spill_to_disk_needed(...), 
    
    map_reduce_stages(...), 
    
    distributed_sql_eta_sec(...), 
    
    skew_detected(...), 
    
    query_admission_ok(...).
