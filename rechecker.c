#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BLOCK_SIZE 4096
#define TOTAL_BLOCKS 64
#define INODE_SIZE 256
#define INODES_PER_BLOCK (BLOCK_SIZE / INODE_SIZE)
#define MAGIC_NUMBER 0xD34D

// File system layout constants from project PDF
#define SUPERBLOCK_BLOCK 0
#define INODE_BITMAP_BLOCK 1
#define DATA_BITMAP_BLOCK 2
#define INODE_TABLE_START 3
#define INODE_TABLE_BLOCKS 5
#define DATA_BLOCKS_START 8
#define TOTAL_DATA_BLOCKS (TOTAL_BLOCKS - DATA_BLOCKS_START)

typedef struct {
    uint16_t magic;
    uint32_t block_size;
    uint32_t total_blocks;
    uint32_t inode_bitmap_blk;
    uint32_t data_bitmap_blk;
    uint32_t inode_table_blk;
    uint32_t first_data_blk;
    uint32_t inode_size;
    uint32_t inode_count;
    uint8_t reserved[4058];
} Superblock;

typedef struct {
    uint32_t mode;
    uint32_t user_id;
    uint32_t group_id;
    uint32_t file_size;
    uint32_t last_access_time;
    uint32_t creation_time;
    uint32_t last_mod_time;
    uint32_t deletion_time;
    uint32_t link_count;
    uint32_t block_count;
    uint32_t direct_block[10];
    uint32_t single_indirect;
    uint32_t double_indirect;
    uint32_t triple_indirect;
    uint8_t reserved[156];
} Inode;

// Function prototypes
void validate_superblock(FILE *img_file, Superblock *superblock, int *errors_found);
void check_inode_bitmap(FILE *img_file, Superblock *superblock, int *errors_found);
void check_data_bitmap(FILE *img_file, Superblock *superblock, int *errors_found);
void check_duplicate_blocks(FILE *img_file, Superblock *superblock, int *errors_found);
void check_bad_blocks(FILE *img_file, Superblock *superblock, int *errors_found);
void fix_inode_bitmap(FILE *img_file, Superblock *superblock);
void fix_data_bitmap(FILE *img_file, Superblock *superblock);
void read_superblock(FILE *img_file, Superblock *superblock);
void read_inode(FILE *img_file, uint32_t inode_num, Inode *inode, Superblock *superblock);
int is_inode_valid(Inode *inode);

// Helper function to read superblock
void read_superblock(FILE *img_file, Superblock *superblock) {
    fseek(img_file, SUPERBLOCK_BLOCK * BLOCK_SIZE, SEEK_SET);
    if (fread(superblock, sizeof(Superblock), 1, img_file) != 1) {
        perror("Failed to read superblock");
        exit(EXIT_FAILURE);
    }
}

// Helper function to read a specific inode
void read_inode(FILE *img_file, uint32_t inode_num, Inode *inode, Superblock *superblock) {
    uint32_t inode_table_offset = superblock->inode_table_blk * BLOCK_SIZE;
    uint32_t inode_offset = inode_num * INODE_SIZE;
    fseek(img_file, inode_table_offset + inode_offset, SEEK_SET);
    if (fread(inode, sizeof(Inode), 1, img_file) != 1) {
        perror("Failed to read inode");
        exit(EXIT_FAILURE);
    }
}

int is_inode_valid(Inode *inode) {
    return (inode->link_count > 0) && (inode->deletion_time == 0);
}

// Superblock validation as per project requirements
void validate_superblock(FILE *img_file, Superblock *superblock, int *errors_found) {
    printf("\n=== Validating Superblock ===\n");

    // Check magic number
    if (superblock->magic != MAGIC_NUMBER) {
        printf("ERROR: Invalid magic number (expected 0x%X, got 0x%X)\n", 
              MAGIC_NUMBER, superblock->magic);
        *errors_found = 1;
    }

    // Check block size
    if (superblock->block_size != BLOCK_SIZE) {
        printf("ERROR: Invalid block size (expected %d, got %d)\n",
              BLOCK_SIZE, superblock->block_size);
        *errors_found = 1;
    }

    // Check total blocks
    if (superblock->total_blocks != TOTAL_BLOCKS) {
        printf("ERROR: Invalid total blocks (expected %d, got %d)\n",
              TOTAL_BLOCKS, superblock->total_blocks);
        *errors_found = 1;
    }

    // Check inode bitmap block
    if (superblock->inode_bitmap_blk != INODE_BITMAP_BLOCK) {
        printf("ERROR: Invalid inode bitmap block (expected %d, got %d)\n",
              INODE_BITMAP_BLOCK, superblock->inode_bitmap_blk);
        *errors_found = 1;
    }

    // Check data bitmap block
    if (superblock->data_bitmap_blk != DATA_BITMAP_BLOCK) {
        printf("ERROR: Invalid data bitmap block (expected %d, got %d)\n",
              DATA_BITMAP_BLOCK, superblock->data_bitmap_blk);
        *errors_found = 1;
    }

    // Check inode table start
    if (superblock->inode_table_blk != INODE_TABLE_START) {
        printf("ERROR: Invalid inode table start block (expected %d, got %d)\n",
              INODE_TABLE_START, superblock->inode_table_blk);
        *errors_found = 1;
    }

    // Check first data block
    if (superblock->first_data_blk != DATA_BLOCKS_START) {
        printf("ERROR: Invalid first data block (expected %d, got %d)\n",
              DATA_BLOCKS_START, superblock->first_data_blk);
        *errors_found = 1;
    }

    // Check inode size
    if (superblock->inode_size != INODE_SIZE) {
        printf("ERROR: Invalid inode size (expected %d, got %d)\n",
              INODE_SIZE, superblock->inode_size);
        *errors_found = 1;
    }

    // Check inode count (should be INODE_TABLE_BLOCKS * INODES_PER_BLOCK)
    uint32_t expected_inodes = INODE_TABLE_BLOCKS * INODES_PER_BLOCK;
    if (superblock->inode_count != expected_inodes) {
        printf("ERROR: Invalid inode count (expected %d, got %d)\n",
              expected_inodes, superblock->inode_count);
        *errors_found = 1;
    }

    if (*errors_found == 0) {
        printf("Superblock is valid.\n");
    }
}

// Inode bitmap consistency checker
void check_inode_bitmap(FILE *img_file, Superblock *superblock, int *errors_found) {
    printf("\n=== Checking Inode Bitmap Consistency ===\n");
    uint8_t inode_bitmap[BLOCK_SIZE];
    fseek(img_file, superblock->inode_bitmap_blk * BLOCK_SIZE, SEEK_SET);
    if (fread(inode_bitmap, BLOCK_SIZE, 1, img_file) != 1) {
        perror("Failed to read inode bitmap");
        exit(EXIT_FAILURE);
    }

    int bitmap_errors = 0;
    for (uint32_t i = 0; i < superblock->inode_count; i++) {
        int is_used = inode_bitmap[i / 8] & (1 << (i % 8));
        Inode inode;
        read_inode(img_file, i, &inode, superblock);

        if (is_used && !is_inode_valid(&inode)) {
            printf("ERROR: Inode %d is marked in bitmap but invalid (links=%u, dtime=%u)\n",
                  i, inode.link_count, inode.deletion_time);
            bitmap_errors++;
        } else if (!is_used && is_inode_valid(&inode)) {
            printf("ERROR: Inode %d is valid but not marked in bitmap\n", i);
            bitmap_errors++;
        }
    }

    if (bitmap_errors > 0) {
        printf("Found %d inode bitmap inconsistencies\n", bitmap_errors);
        *errors_found = 1;
        fix_inode_bitmap(img_file, superblock);
    } else {
        printf("Inode bitmap is consistent.\n");
    }
}

// Data bitmap consistency checker
void check_data_bitmap(FILE *img_file, Superblock *superblock, int *errors_found) {
    printf("\n=== Checking Data Bitmap Consistency ===\n");
    uint8_t data_bitmap[BLOCK_SIZE];
    uint8_t block_refcount[TOTAL_BLOCKS] = {0};

    // Read data bitmap
    fseek(img_file, superblock->data_bitmap_blk * BLOCK_SIZE, SEEK_SET);
    if (fread(data_bitmap, BLOCK_SIZE, 1, img_file) != 1) {
        perror("Failed to read data bitmap");
        exit(EXIT_FAILURE);
    }

    // First pass: count references to each block
    for (uint32_t i = 0; i < superblock->inode_count; i++) {
        Inode inode;
        read_inode(img_file, i, &inode, superblock);

        if (!is_inode_valid(&inode)) {
            continue;
        }

        // Check direct blocks
        for (int j = 0; j < 10; j++) {
            if (inode.direct_block[j] != 0) {
                if (inode.direct_block[j] >= TOTAL_BLOCKS) {
                    printf("ERROR: Inode %d references invalid block %u\n",
                          i, inode.direct_block[j]);
                    (*errors_found)++;
                } else {
                    block_refcount[inode.direct_block[j]]++;
                }
            }
        }
    }

    // Second pass: verify bitmap matches reference counts
    int bitmap_errors = 0;
    for (uint32_t i = superblock->first_data_blk; i < TOTAL_BLOCKS; i++) {
        int is_used = data_bitmap[(i - DATA_BLOCKS_START) / 8] & (1 << ((i - DATA_BLOCKS_START) % 8));
        int ref_count = block_refcount[i];

        if (is_used && ref_count == 0) {
            printf("ERROR: Block %u is marked used but not referenced\n", i);
            bitmap_errors++;
        } else if (!is_used && ref_count > 0) {
            printf("ERROR: Block %u is referenced but not marked used\n", i);
            bitmap_errors++;
        } else if (ref_count > 1) {
            printf("ERROR: Block %u is referenced %d times (duplicate)\n", i, ref_count);
            bitmap_errors++;
        }
    }

    if (bitmap_errors > 0) {
        printf("Found %d data bitmap inconsistencies\n", bitmap_errors);
        *errors_found = 1;
        fix_data_bitmap(img_file, superblock);
    } else {
        printf("Data bitmap is consistent.\n");
    }
}

// Duplicate block checker
void check_duplicate_blocks(FILE *img_file, Superblock *superblock, int *errors_found) {
    printf("\n=== Checking for Duplicate Blocks ===\n");
    uint32_t block_owners[TOTAL_BLOCKS] = {0};
    int duplicates = 0;

    for (uint32_t i = 0; i < superblock->inode_count; i++) {
        Inode inode;
        read_inode(img_file, i, &inode, superblock);

        if (!is_inode_valid(&inode)) {
            continue;
        }

        // Check direct blocks
        for (int j = 0; j < 10; j++) {
            uint32_t blk = inode.direct_block[j];
            if (blk != 0) {
                if (blk >= TOTAL_BLOCKS) {
                    printf("ERROR: Inode %u references invalid block %u\n", i, blk);
                    (*errors_found)++;
                } else if (block_owners[blk] != 0) {
                    printf("ERROR: Block %u is referenced by both inode %u and %u\n",
                          blk, i, block_owners[blk]-1);
                    duplicates++;
                } else {
                    block_owners[blk] = i + 1;
                }
            }
        }
    }

    if (duplicates > 0) {
        printf("Found %d duplicate block references\n", duplicates);
        *errors_found = 1;
    } else {
        printf("No duplicate blocks found.\n");
    }
}

// Bad block checker
void check_bad_blocks(FILE *img_file, Superblock *superblock, int *errors_found) {
    printf("\n=== Checking for Bad Blocks ===\n");
    int bad_blocks = 0;

    for (uint32_t i = 0; i < superblock->inode_count; i++) {
        Inode inode;
        read_inode(img_file, i, &inode, superblock);

        if (!is_inode_valid(&inode)) {
            continue;
        }

        // Check direct blocks
        for (int j = 0; j < 10; j++) {
            uint32_t blk = inode.direct_block[j];
            if (blk != 0 && (blk >= TOTAL_BLOCKS || blk < DATA_BLOCKS_START)) {
                printf("ERROR: Inode %u references bad block %u\n", i, blk);
                bad_blocks++;
            }
        }
    }

    if (bad_blocks > 0) {
        printf("Found %d bad block references\n", bad_blocks);
        *errors_found = 1;
    } else {
        printf("No bad blocks found.\n");
    }
}

// Fix inode bitmap inconsistencies
void fix_inode_bitmap(FILE *img_file, Superblock *superblock) {
    printf("Fixing inode bitmap...\n");
    uint8_t inode_bitmap[BLOCK_SIZE] = {0};

    for (uint32_t i = 0; i < superblock->inode_count; i++) {
        Inode inode;
        read_inode(img_file, i, &inode, superblock);

        if (is_inode_valid(&inode)) {
            inode_bitmap[i / 8] |= (1 << (i % 8));
        }
    }

    fseek(img_file, superblock->inode_bitmap_blk * BLOCK_SIZE, SEEK_SET);
    if (fwrite(inode_bitmap, BLOCK_SIZE, 1, img_file) != 1) {
        perror("Failed to write fixed inode bitmap");
    }
}

// Fix data bitmap inconsistencies
void fix_data_bitmap(FILE *img_file, Superblock *superblock) {
    printf("Fixing data bitmap...\n");
    uint8_t data_bitmap[BLOCK_SIZE] = {0};
    uint8_t block_refcount[TOTAL_BLOCKS] = {0};

    for (uint32_t i = 0; i < superblock->inode_count; i++) {
        Inode inode;
        read_inode(img_file, i, &inode, superblock);

        if (!is_inode_valid(&inode)) {
            continue;
        }

        for (int j = 0; j < 10; j++) {
            if (inode.direct_block[j] != 0 && inode.direct_block[j] < TOTAL_BLOCKS) {
                block_refcount[inode.direct_block[j]]++;
            }
        }
    }

    for (uint32_t i = DATA_BLOCKS_START; i < TOTAL_BLOCKS; i++) {
        if (block_refcount[i] > 0) {
            data_bitmap[(i - DATA_BLOCKS_START) / 8] |= (1 << ((i - DATA_BLOCKS_START) % 8));
        }
    }

    fseek(img_file, superblock->data_bitmap_blk * BLOCK_SIZE, SEEK_SET);
    if (fwrite(data_bitmap, BLOCK_SIZE, 1, img_file) != 1) {
        perror("Failed to write fixed data bitmap");
    }
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        printf("Usage: %s <image_file>\n", argv[0]);
        return EXIT_FAILURE;
    }

    FILE *img_file = fopen(argv[1], "r+b");
    if (img_file == NULL) {
        perror("Failed to open image file");
        return EXIT_FAILURE;
    }

    Superblock superblock;
    read_superblock(img_file, &superblock);

    int errors_found = 0;
    validate_superblock(img_file, &superblock, &errors_found);
    check_inode_bitmap(img_file, &superblock, &errors_found);
    check_data_bitmap(img_file, &superblock, &errors_found);
    check_duplicate_blocks(img_file, &superblock, &errors_found);
    check_bad_blocks(img_file, &superblock, &errors_found);

    if (errors_found == 0) {
        printf("\n=== Result ===\nNo errors found. Filesystem is consistent.\n");
    } else {
        printf("\n=== Result ===\nFound %d errors in filesystem.\n", errors_found);
    }

    fclose(img_file);
    return errors_found ? EXIT_FAILURE : EXIT_SUCCESS;
}