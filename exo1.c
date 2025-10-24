#include "tosfs.h"
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

struct tosfs_superblock *superblock;
struct tosfs_inode *inode_table;
struct tosfs_dentry *dentry_table;
int fd;

void tosfs_init()
{
    fd = open("test_tosfs_files", O_RDWR);
    if (fd < 0)
    {
        perror("Error opening file");
        return;
    }

    superblock = mmap(NULL, TOSFS_BLOCK_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (superblock == MAP_FAILED)
    {
        perror("Error mapping superblock");
        close(fd);
        return;
    }
    else
    {
        printf("Superblock mapped successfully.\n");
        printf("TOSFS Superblock Information:\n");
        printf("Magic Number: 0x%x\n", superblock->magic);
        printf("Block Bitmap: 0x" PRINTF_BINARY_PATTERN_INT32 "\n", PRINTF_BYTE_TO_BINARY_INT32(superblock->block_bitmap));
        printf("Inode Bitmap: 0x" PRINTF_BINARY_PATTERN_INT32 "\n", PRINTF_BYTE_TO_BINARY_INT32(superblock->inode_bitmap));
        printf("Block Size: %u bytes\n", superblock->block_size);
        printf("Total Blocks: %u\n", superblock->blocks);
        printf("Total Inodes: %u\n", superblock->inodes);
        printf("Root Inode: %u\n", superblock->root_inode);
    }

    if (superblock->magic != TOSFS_MAGIC)
    {
        fprintf(stderr, "Invalid superblock magic number\n");
        munmap(superblock, TOSFS_BLOCK_SIZE);
        close(fd);
        return;
    }
    else
    {
        printf("Superblock magic number is valid.\n");
    }

    inode_table = mmap(NULL, TOSFS_INODE_SIZE * superblock->inodes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, TOSFS_INODE_BLOCK * TOSFS_BLOCK_SIZE);
    if (inode_table == MAP_FAILED)
    {
        perror("Error mapping inode table");
        munmap(superblock, TOSFS_BLOCK_SIZE);
        close(fd);
        return;
    }
    else
    {
        printf("Inode table mapped successfully.\n");
        for (int i = 0; i < superblock->inodes; i++)
        {
            struct tosfs_inode *inode = &inode_table[i];
            printf("Inode %u: Block No: %u, UID: %u, GID: %u, Mode: %o, Size: %u, Links: %u\n",
                   inode->inode, inode->block_no, inode->uid, inode->gid, inode->mode, inode->size, inode->nlink);
        }
    }

    dentry_table = mmap(NULL, TOSFS_BLOCK_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, TOSFS_ROOT_BLOCK * TOSFS_BLOCK_SIZE);
    if (dentry_table == MAP_FAILED)
    {
        perror("Error mapping dentry table");
        munmap(inode_table, TOSFS_INODE_SIZE * superblock->inodes);
        munmap(superblock, TOSFS_BLOCK_SIZE);
        close(fd);
        return;
    }
    else
    {
        printf("Dentry table mapped successfully.\n");
        for (int i = 0; i < superblock->inodes; i++)
        { 
            struct tosfs_dentry *dentry = &dentry_table[i];
            printf("Dentry %u: Inode No: %u, Name: %s\n", i, dentry->inode, dentry->name);
        }
    }
}

int main()
{
    tosfs_init();
    close(fd);

    return 0;
}