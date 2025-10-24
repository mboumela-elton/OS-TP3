#include "tosfs.h"

#define FUSE_USE_VERSION 26

#include <fuse_lowlevel.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <assert.h>

struct tosfs_superblock *superblock;
struct tosfs_inode *inode_table;
struct tosfs_dentry *dentry_table;
int dir_add(const char *name, __u32 inode_no);
int fd;

void tosfs_init(void *userdata, struct fuse_conn_info *conn)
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

    inode_table = mmap(NULL, TOSFS_INODE_SIZE * superblock->blocks, PROT_READ | PROT_WRITE, MAP_SHARED, fd, TOSFS_INODE_BLOCK * TOSFS_BLOCK_SIZE);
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

void tosfs_getattr(fuse_req_t req, fuse_ino_t ino, struct fuse_file_info *fi)
{
    struct tosfs_inode *inode = &inode_table[ino];
    struct stat st;

    memset(&st, 0, sizeof(st));
    st.st_ino = ino;
    st.st_mode = inode->mode;
    st.st_size = inode->size;
    st.st_nlink = inode->nlink;
    st.st_uid = inode->uid;
    st.st_gid = inode->gid;

    fuse_reply_attr(req, &st, 1);
}

struct dirbuf {
    char *p;
    size_t size;
};

static void dirbuf_add(fuse_req_t req, struct dirbuf *b, const char *name, fuse_ino_t ino) {
    struct stat stbuf;
    size_t oldsize = b->size;

    b->size += fuse_add_direntry(req, NULL, 0, name, NULL, 0);
    b->p = (char *) realloc(b->p, b->size);
    memset(&stbuf, 0, sizeof(stbuf));
    
    stbuf.st_ino = ino;
    stbuf.st_mode = S_IFDIR;
    fuse_add_direntry(req, b->p + oldsize, b->size - oldsize, name, &stbuf, b->size);
}

#define min(x, y) ((x) < (y) ? (x) : (y))

static int reply_buf_limited(fuse_req_t req, const char *buf, size_t bufsize, off_t off, size_t maxsize) {
    if (off < bufsize)
        return fuse_reply_buf(req, buf + off, min(bufsize - off, maxsize));
    else
        return fuse_reply_buf(req, NULL, 0);
}

void tosfs_readdir(fuse_req_t req, fuse_ino_t ino, size_t size, off_t off, struct fuse_file_info *fi) {
    (void) fi;

    if (ino != TOSFS_ROOT_INODE) {
        fuse_reply_err(req, ENOTDIR);
        return;
    }

    struct dirbuf b;
    memset(&b, 0, sizeof(b));

    dirbuf_add(req, &b, ".", TOSFS_ROOT_INODE);

    for (int i = 0; i < superblock->inodes; i++) {
        if (inode_table[i].inode != 0) { 
            struct tosfs_dentry *dentry = &dentry_table[i];
            if (dentry->inode != 0) {
                dirbuf_add(req, &b, dentry->name, dentry->inode);
            }
        }
    }

    reply_buf_limited(req, b.p, b.size, off, size);
    free(b.p);
}

void tosfs_lookup(fuse_req_t req, fuse_ino_t parent, const char *name) {
    for (int i = 0; i < superblock->inodes; i++) {
        struct tosfs_dentry *dentry = &dentry_table[i];

        if (strcmp(dentry->name, name) == 0 && dentry->inode != 0) {
            struct tosfs_inode *inode = &inode_table[dentry->inode];

            struct fuse_entry_param entry = {0};
            entry.ino = dentry->inode;
            entry.attr_timeout = 1;
            entry.entry_timeout = 1;
            entry.attr.st_ino = dentry->inode;
            entry.attr.st_mode = inode->mode;
            entry.attr.st_nlink = inode->nlink;
            entry.attr.st_size = inode->size;
            entry.attr.st_uid = inode->uid;
            entry.attr.st_gid = inode->gid;

            fuse_reply_entry(req, &entry);
            return;
        }
    }

    fuse_reply_err(req, ENOENT);
}

void tosfs_read(fuse_req_t req, fuse_ino_t ino, size_t size, off_t offset, struct fuse_file_info *fi) {
    struct tosfs_inode *inode = &inode_table[ino];

    if (offset >= inode->size) {
        fuse_reply_buf(req, NULL, 0); 
        return;
    }

    size_t to_read = inode->size - offset;
    if (to_read > size) {
        to_read = size;
    }

    char *buffer = malloc(to_read);
    if (buffer == NULL) {
        fuse_reply_err(req, ENOMEM);
        return;
    }

    lseek(fd, inode->block_no * TOSFS_BLOCK_SIZE + offset, SEEK_SET);
    read(fd, buffer, to_read);

    fuse_reply_buf(req, buffer, to_read);

    free(buffer);
}

int dir_add(const char *name, __u32 inode_no) {
    for (int i = 0; i < superblock->inodes; i++) {
        struct tosfs_dentry *dentry = &dentry_table[i];
        if (dentry->inode == 0) {
            dentry->inode = inode_no;
            strncpy(dentry->name, name, TOSFS_MAX_NAME_LENGTH);
            return 0;
        }
    }
    return -ENOSPC;
}
void tosfs_create(fuse_req_t req, fuse_ino_t parent, const char *name,
                  mode_t mode, struct fuse_file_info *fi) {
    if (parent != TOSFS_ROOT_INODE) {
        fuse_reply_err(req, ENOENT);
        return;
    }

    int inode_no = -1;
    for (int i = 0; i < superblock->inodes; i++) {
        if (inode_table[i].inode == 0) {
            inode_no = i;
            break;
        }
    }

    if (inode_no == -1) {
        fuse_reply_err(req, ENOSPC);
        return;
    }

    int block_no = -1;
    for (int i = TOSFS_ROOT_BLOCK + 1; i < superblock->blocks; i++) {
        if (!(superblock->block_bitmap & (1 << i))) {
            block_no = i;
            superblock->block_bitmap |= (1 << i);
            break;
        }
    }

    if (block_no == -1) {
        fuse_reply_err(req, ENOSPC);
        return;
    }

    struct tosfs_inode *inode = &inode_table[inode_no];
    inode->inode = inode_no;
    inode->block_no = block_no;
    inode->uid = getuid();
    inode->gid = getgid();
    inode->mode = mode;
    inode->perm = 0644;
    inode->size = 0;
    inode->nlink = 1;

    if (dir_add(name, inode_no) != 0) {
        fuse_reply_err(req, ENOSPC);
        return;
    }

    struct fuse_entry_param e = {0};
    e.ino = inode_no;
    e.attr_timeout = 1;
    e.entry_timeout = 1;
    e.attr.st_ino = inode_no;
    e.attr.st_mode = mode;
    e.attr.st_nlink = 1;
    e.attr.st_uid = inode->uid;
    e.attr.st_gid = inode->gid;
    e.attr.st_size = 0;

    fuse_reply_entry(req, &e);
}


static struct fuse_lowlevel_ops tosfs_oper = {
    .init = tosfs_init,
    .getattr = tosfs_getattr,
    .readdir = tosfs_readdir,
    .lookup = tosfs_lookup,
    .create = tosfs_create,
    .read = tosfs_read,
};

int main(int argc, char *argv[])
{
    struct fuse_args args = FUSE_ARGS_INIT(argc, argv);
    struct fuse_chan *ch;
    char *mountpoint;
    int err = -1;

    if (fuse_parse_cmdline(&args, &mountpoint, NULL, NULL) != -1 &&
        (ch = fuse_mount(mountpoint, &args)) != NULL)
    {
        struct fuse_session *se;

        se = fuse_lowlevel_new(&args, &tosfs_oper,
                               sizeof(tosfs_oper), NULL);
        if (se != NULL)
        {
            if (fuse_set_signal_handlers(se) != -1)
            {
                fuse_session_add_chan(se, ch);
                err = fuse_session_loop(se);
                fuse_remove_signal_handlers(se);
                fuse_session_remove_chan(ch);
            }
            fuse_session_destroy(se);
        }
        fuse_unmount(mountpoint, ch);
    }
    fuse_opt_free_args(&args);

    return err ? 1 : 0;
}

