#include "fs/lrfs/lrfs.h"
#include "fs/vfs/vfs.h"
#include "libk/kheap.h"

static dirent_t dirent;
static lrfs_rd_header_t* initrd_header;
static lrfs_file_header_t* initrd_file_headers;
static vfs_node_t* rd_root;
static vfs_node_t* rd_nodes;
static u32int initrd_address;
static u32int nroot_nodes;
static s32int fstop_inode = -1;

static bool lrfs_header_name_equals( const lrfs_file_header_t* header, const char* name )
{
    u32int i = 0;
    while( i < sizeof(header->name) && name[i] && header->name[i] == name[i] )
        i++;

    return i < sizeof(header->name) && !name[i] && !header->name[i];
}

static bool lrfs_top_directory_at( u32int wanted, char* name )
{
    if( fstop_inode < 0 )
        return false;

    lrfs_file_header_t* header = &initrd_file_headers[fstop_inode];
    const u8int* list = (const u8int*)(initrd_address + header->offset);
    u32int list_length = header->length;
    u32int start = 0;
    u32int index = 0;

    for( u32int end = 0; end <= list_length; end++ )
    {
        if( end < list_length && list[end] != ';' )
            continue;

        u32int token_start = start;
        u32int token_end = end;
        while( token_start < token_end &&
               (list[token_start] == ' ' || list[token_start] == '\t' || list[token_start] == '\r' || list[token_start] == '\n') )
            token_start++;
        while( token_end > token_start &&
               (list[token_end - 1] == ' ' || list[token_end - 1] == '\t' || list[token_end - 1] == '\r' || list[token_end - 1] == '\n') )
            token_end--;

        if( token_start < token_end )
        {
            u32int length = token_end - token_start;
            if( length >= sizeof(((vfs_node_t*)0)->name) )
                return false;

            if( index == wanted )
            {
                for( u32int i = 0; i < length; i++ )
                    name[i] = (char)list[token_start + i];

                name[length] = '\0';
                return true;
            }

            index++;
        }

        start = end + 1;
    }

    return false;
}

static bool lrfs_is_top_directory( const char* name )
{
    char candidate[128];
    for( u32int i = 0; lrfs_top_directory_at( i, candidate ); i++ )
        if( strcmp( candidate, name ) == 0 )
            return true;

    return false;
}

static bool lrfs_build_directory_path( vfs_node_t* node, char* path )
{
    vfs_node_t* components[64];
    u32int count = 0;
    u32int length = 0;

    while( node && node != rd_root )
    {
        if( count == sizeof(components) / sizeof(components[0]) )
            return false;

        components[count++] = node;
        node = node->parent;
    }

    if( node != rd_root )
        return false;

    while( count )
    {
        const char* component = components[--count]->name;
        u32int component_length = 0;
        while( component_length < sizeof(components[0]->name) && component[component_length] )
            component_length++;

        if( component_length == 0 || length + component_length + (length ? 1 : 0) >= sizeof(initrd_file_headers[0].name) )
            return false;

        if( length )
            path[length++] = '/';

        for( u32int i = 0; i < component_length; i++ )
            path[length + i] = component[i];

        length += component_length;
    }

    path[length] = '\0';
    return true;
}

static bool lrfs_build_child_path( const char* parent_path, const char* name, char* path )
{
    u32int parent_length = 0;
    u32int name_length = 0;

    while( parent_path[parent_length] )
        parent_length++;

    while( name[name_length] )
    {
        if( name[name_length] == '/' || name_length >= sizeof(initrd_file_headers[0].name) - 1 )
            return false;

        name_length++;
    }

    if( name_length == 0 || (name_length == 1 && name[0] == '.') || (name_length == 2 && name[0] == '.' && name[1] == '.') )
        return false;

    u32int length = 0;
    if( parent_length + name_length + (parent_length ? 1 : 0) >= sizeof(initrd_file_headers[0].name) )
        return false;

    for( u32int i = 0; i < parent_length; i++ )
        path[length++] = parent_path[i];

    if( parent_length )
        path[length++] = '/';

    for( u32int i = 0; i < name_length; i++ )
        path[length++] = name[i];

    path[length] = '\0';
    return true;
}

static bool lrfs_get_remainder( const lrfs_file_header_t* header, const char* parent_path, const char** remainder )
{
    const char* file_path = (const char*)header->name;
    u32int parent_length = 0;
    while( parent_path[parent_length] )
        parent_length++;

    if( parent_length == 0 )
    {
        *remainder = file_path;
        return file_path[0] != '\0';
    }

    for( u32int i = 0; i < parent_length; i++ )
        if( file_path[i] != parent_path[i] )
            return false;

    if( file_path[parent_length] != '/' || file_path[parent_length + 1] == '\0' )
        return false;

    *remainder = file_path + parent_length + 1;
    return true;
}

static bool lrfs_has_directory_child( const char* path )
{
    u32int path_length = 0;
    while( path[path_length] )
        path_length++;

    for( u32int i = 0; i < nroot_nodes; i++ )
    {
        const char* file_path = (const char*)initrd_file_headers[i].name;
        u32int j = 0;
        while( j < path_length && file_path[j] == path[j] )
            j++;

        if( j == path_length && file_path[j] == '/' && file_path[j + 1] )
            return true;
    }

    return false;
}

static bool lrfs_child_directory_seen( const char* parent_path, u32int before, const char* candidate, u32int candidate_length )
{
    for( u32int i = 0; i < before; i++ )
    {
        const char* remainder;
        if( !lrfs_get_remainder( &initrd_file_headers[i], parent_path, &remainder ) )
            continue;

        u32int length = 0;
        while( remainder[length] && remainder[length] != '/' )
            length++;

        if( remainder[length] != '/' || length != candidate_length )
            continue;

        u32int j = 0;
        while( j < length && remainder[j] == candidate[j] )
            j++;

        if( j == length )
            return true;
    }

    return false;
}

static dirent_t* lrfs_emit_dirent( const char* name, u32int inode )
{
    u32int i = 0;
    while( i < sizeof(dirent.name) - 1 && name[i] )
    {
        dirent.name[i] = name[i];
        i++;
    }

    dirent.name[i] = '\0';
    dirent.ino = inode;
    return &dirent;
}

static u32int lrfs_read( vfs_node_t* node, u32int offset, u32int size, u8int* buf )
{
    if( node->inode >= nroot_nodes || !buf )
        return 0;

    lrfs_file_header_t* header = &initrd_file_headers[node->inode];
    if( offset >= header->length )
        return 0;

    if( size > header->length - offset )
        size = header->length - offset;

    memcpy( buf, (u8int*)(initrd_address + header->offset + offset), size );
    return size;
}

static dirent_t* lrfs_readdir( vfs_node_t* node, u32int index )
{
    char parent_path[64];
    if( !lrfs_build_directory_path( node, parent_path ) )
        return 0;

    u32int visible_index = 0;
    if( !parent_path[0] )
    {
        char top_directory[128];
        for( u32int i = 0; lrfs_top_directory_at( i, top_directory ); i++ )
        {
            if( visible_index++ == index )
                return lrfs_emit_dirent( top_directory, i );
        }
    }

    for( u32int i = 0; i < nroot_nodes; i++ )
    {
        const char* remainder;
        if( !lrfs_get_remainder( &initrd_file_headers[i], parent_path, &remainder ) )
            continue;

        u32int child_length = 0;
        while( remainder[child_length] && remainder[child_length] != '/' )
            child_length++;

        if( !child_length )
            continue;

        if( remainder[child_length] == '/' )
        {
            if( !parent_path[0] )
                continue;

            if( lrfs_child_directory_seen( parent_path, i, remainder, child_length ) )
                continue;

            char child_name[128];
            if( child_length >= sizeof(child_name) )
                continue;

            for( u32int j = 0; j < child_length; j++ )
                child_name[j] = remainder[j];

            child_name[child_length] = '\0';
            if( visible_index++ == index )
                return lrfs_emit_dirent( child_name, 0 );
        }
        else
        {
            if( !parent_path[0] && lrfs_is_top_directory( remainder ) )
                continue;

            if( visible_index++ == index )
                return lrfs_emit_dirent( rd_nodes[i].name, i );
        }
    }

    return 0;
}

static vfs_node_t* lrfs_finddir( vfs_node_t* node, char* name )
{
    char parent_path[64];
    char child_path[64];
    if( !lrfs_build_directory_path( node, parent_path ) || !lrfs_build_child_path( parent_path, name, child_path ) )
        return 0;

    if( !parent_path[0] && lrfs_is_top_directory( name ) )
    {
        vfs_node_t* directory = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
        if( !directory )
            return 0;

        memset( (u8int*)directory, 0, sizeof(vfs_node_t) );
        for( u32int i = 0; name[i]; i++ )
            directory->name[i] = name[i];
        
        directory->flags = FS_DIRECTORY;
        directory->readdir = lrfs_readdir;
        directory->finddir = lrfs_finddir;
        directory->parent = node;
        return directory;
    }

    for( u32int i = 0; i < nroot_nodes; i++ )
        if( lrfs_header_name_equals( &initrd_file_headers[i], child_path ) )
            return &rd_nodes[i];

    if( lrfs_has_directory_child( child_path ) )
    {
        vfs_node_t* directory = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
        if( !directory )
            return 0;

        memset( (u8int*)directory, 0, sizeof(vfs_node_t) );
        for( u32int i = 0; name[i]; i++ )
            directory->name[i] = name[i];

        directory->flags = FS_DIRECTORY;
        directory->readdir = lrfs_readdir;
        directory->finddir = lrfs_finddir;
        directory->parent = node;
        return directory;
    }

    return 0;
}

vfs_node_t* lrfs_init( u32int address )
{
    initrd_address = address;
    initrd_header = (lrfs_rd_header_t*)address;
    initrd_file_headers = (lrfs_file_header_t*)(address + sizeof(lrfs_rd_header_t));
    nroot_nodes = initrd_header->num_files;
    fstop_inode = -1;

    rd_root = (vfs_node_t*)kmalloc( sizeof(vfs_node_t) );
    if( !rd_root )
        return 0;

    memset( (u8int*)rd_root, 0, sizeof(vfs_node_t) );
    rd_root->name[0] = '/';
    rd_root->flags = FS_DIRECTORY;
    rd_root->readdir = lrfs_readdir;
    rd_root->finddir = lrfs_finddir;

    rd_nodes = nroot_nodes ? (vfs_node_t*)kmalloc( sizeof(vfs_node_t) * nroot_nodes ) : 0;
    if( nroot_nodes && !rd_nodes )
        return 0;

    if( rd_nodes )
        memset( (u8int*)rd_nodes, 0, sizeof(vfs_node_t) * nroot_nodes );

    for( u32int i = 0; i < nroot_nodes; i++ )
    {
        const char* path = (const char*)initrd_file_headers[i].name;
        u32int basename = 0;
        for( u32int j = 0; path[j]; j++ )
            if( path[j] == '/' )
                basename = j + 1;

        u32int name_length = 0;
        while( path[basename + name_length] && name_length < sizeof(rd_nodes[i].name) - 1 )
        {
            rd_nodes[i].name[name_length] = path[basename + name_length];
            name_length++;
        }
        
        rd_nodes[i].length = initrd_file_headers[i].length;
        rd_nodes[i].inode = i;
        rd_nodes[i].flags = FS_FILE;
        rd_nodes[i].read = lrfs_read;

        if( lrfs_header_name_equals( &initrd_file_headers[i], "fstop.txt" ) )
            fstop_inode = (s32int)i;
    }

    return rd_root;
}
