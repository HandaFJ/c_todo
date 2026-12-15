#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int id;
    char *title;   // ヒープ上の文字列バッファ
} Todo;

typedef struct {
    Todo *items;   // ヒープ上の Todo 配列
    size_t count;
    size_t capacity;
    int next_id;
} TodoList;

typedef struct {
    TodoList *list;
    GtkEntry *entry;
    GtkListBox *listbox;
    int editing_id; // 編集中（>= 1）の Todo ID、編集中でなければ 0
    guint rebuild_source_id; // 予約済みの再構築(idle)ソース ID、無ければ 0
} AppUi;

typedef struct {
    AppUi *ui;
    GtkEntry *edit_entry;
    int todo_id;
} EditContext;

/* =========================================================
 * メモリ観察用フック（最初は空。あとからログやメモリマップを追加可能）
 * ========================================================= */
static void mem_trace_realloc(const TodoList *list, size_t old_cap, size_t new_cap,
                              const Todo *old_items, const Todo *new_items) {
    (void)list;
    (void)old_cap;
    (void)new_cap;
    (void)old_items;
    (void)new_items;
}

static void mem_trace_add(const TodoList *list, const Todo *added) {
    (void)list;
    (void)added;
}

static void mem_trace_edit(const TodoList *list, int id,
                           const char *old_ptr, const char *new_ptr) {
    (void)list;
    (void)id;
    (void)old_ptr;
    (void)new_ptr;
}

static void mem_trace_remove(const TodoList *list, int id, const char *freed_ptr) {
    (void)list;
    (void)id;
    (void)freed_ptr;
}

static void mem_trace_cleanup(const TodoList *list) {
    (void)list;
}

/* =========================================================
 * メモリ管理ロジック（TodoList）
 * ========================================================= */
static char *dup_string(const char *src) {
    size_t len = strlen(src) + 1;
    char *dst = malloc(len);
    if (!dst) {
        return NULL;
    }
    memcpy(dst, src, len);
    return dst;
}

static void init_list(TodoList *list) {
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
    list->next_id = 1;
}

static int add_todo(TodoList *list, const char *title) {
    if (list->count == list->capacity) {
        size_t new_cap = (list->capacity == 0) ? 2 : list->capacity * 2;
        Todo *old_items = list->items;
        size_t old_cap = list->capacity;

        Todo *resized = realloc(list->items, new_cap * sizeof(Todo));
        if (!resized) {
            return -1;
        }
        list->items = resized;
        list->capacity = new_cap;

        mem_trace_realloc(list, old_cap, new_cap, old_items, list->items);
    }

    char *copied = dup_string(title);
    if (!copied) {
        return -1;
    }

    Todo *t = &list->items[list->count];
    t->id = list->next_id++;
    t->title = copied;
    list->count++;

    mem_trace_add(list, t);
    return 0;
}

static int edit_todo_title(TodoList *list, int id, const char *new_title) {
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i].id == id) {
            char *next_title = dup_string(new_title);
            if (!next_title) {
                return -1;
            }

            const char *old_ptr = list->items[i].title; // free後は値の比較用のみ（参照禁止）
            free(list->items[i].title);
            list->items[i].title = next_title;

            mem_trace_edit(list, id, old_ptr, list->items[i].title);
            return 0;
        }
    }
    return -1;
}

static int remove_todo(TodoList *list, int id) {
    for (size_t i = 0; i < list->count; i++) {
        if (list->items[i].id == id) {
            const char *freed_ptr = list->items[i].title;
            free(list->items[i].title);
            list->items[i].title = NULL;

            if (i + 1 < list->count) {
                memmove(&list->items[i],
                        &list->items[i + 1],
                        (list->count - i - 1) * sizeof(Todo));
            }
            list->count--;

            mem_trace_remove(list, id, freed_ptr);
            return 0;
        }
    }
    return -1;
}

static void free_list(TodoList *list) {
    mem_trace_cleanup(list);

    for (size_t i = 0; i < list->count; i++) {
        free(list->items[i].title);
        list->items[i].title = NULL;
    }
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

/* =========================================================
 * GTK4 UI ロジック
 * ========================================================= */
static void on_delete_clicked(GtkButton *button, gpointer user_data);
static void on_start_edit_clicked(GtkButton *button, gpointer user_data);
static void on_commit_edit(GtkWidget *widget, gpointer user_data);

static void rebuild_listbox(AppUi *ui) {
    GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(ui->listbox));
    while (child != NULL) {
        GtkWidget *next = gtk_widget_get_next_sibling(child);
        gtk_list_box_remove(ui->listbox, child);
        child = next;
    }

    for (size_t i = 0; i < ui->list->count; i++) {
        const Todo *t = &ui->list->items[i];

        GtkWidget *focus_target = NULL;
        GtkWidget *row_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        gtk_widget_set_margin_top(row_box, 4);
        gtk_widget_set_margin_bottom(row_box, 4);
        gtk_widget_set_margin_start(row_box, 8);
        gtk_widget_set_margin_end(row_box, 8);

        if (ui->editing_id == t->id) {
            GtkWidget *edit_entry = gtk_entry_new();
            focus_target = edit_entry;
            gtk_editable_set_text(GTK_EDITABLE(edit_entry), t->title);
            gtk_widget_set_hexpand(edit_entry, TRUE);

            GtkWidget *save_btn = gtk_button_new_with_label("確定");

            EditContext *ctx = g_new0(EditContext, 1);
            ctx->ui = ui;
            ctx->edit_entry = GTK_ENTRY(edit_entry);
            ctx->todo_id = t->id;
            g_object_set_data_full(G_OBJECT(row_box), "edit-ctx", ctx, g_free);

            g_signal_connect(edit_entry, "activate", G_CALLBACK(on_commit_edit), ctx);
            g_signal_connect(save_btn, "clicked", G_CALLBACK(on_commit_edit), ctx);

            gtk_box_append(GTK_BOX(row_box), edit_entry);
            gtk_box_append(GTK_BOX(row_box), save_btn);
        } else {
            GtkWidget *label = gtk_label_new(t->title);
            gtk_widget_set_hexpand(label, TRUE);
            gtk_label_set_xalign(GTK_LABEL(label), 0.0f);

            GtkWidget *edit_btn = gtk_button_new_with_label("編集");
            g_object_set_data(G_OBJECT(edit_btn), "todo-id", GINT_TO_POINTER(t->id));
            g_signal_connect(edit_btn, "clicked", G_CALLBACK(on_start_edit_clicked), ui);

            GtkWidget *del_btn = gtk_button_new_with_label("削除");
            g_object_set_data(G_OBJECT(del_btn), "todo-id", GINT_TO_POINTER(t->id));
            g_signal_connect(del_btn, "clicked", G_CALLBACK(on_delete_clicked), ui);

            gtk_box_append(GTK_BOX(row_box), label);
            gtk_box_append(GTK_BOX(row_box), edit_btn);
            gtk_box_append(GTK_BOX(row_box), del_btn);
        }

        gtk_list_box_append(ui->listbox, row_box);

        if (focus_target != NULL) {
            gtk_widget_grab_focus(focus_target);
        }
    }
}

/* シグナルハンドラの中で、そのシグナルを発したウィジェット自身を破棄してはいけない。
 * （編集用 Entry が activate 処理中に消えると、IME/カーソル更新で Pango-CRITICAL が出る）
 * そのため再構築はメインループの idle に遅延させる。 */
static gboolean rebuild_idle_cb(gpointer user_data) {
    AppUi *ui = user_data;
    ui->rebuild_source_id = 0;
    if (ui->listbox != NULL) {
        rebuild_listbox(ui);
    }
    return G_SOURCE_REMOVE;
}

static void schedule_rebuild(AppUi *ui) {
    if (ui->rebuild_source_id == 0 && ui->listbox != NULL) {
        ui->rebuild_source_id = g_idle_add(rebuild_idle_cb, ui);
    }
}

static void on_window_destroy(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    AppUi *ui = user_data;
    g_clear_handle_id(&ui->rebuild_source_id, g_source_remove);
    ui->listbox = NULL;
    ui->entry = NULL;
}

static void on_start_edit_clicked(GtkButton *button, gpointer user_data) {
    AppUi *ui = user_data;
    ui->editing_id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "todo-id"));
    schedule_rebuild(ui);
}

static void on_commit_edit(GtkWidget *widget, gpointer user_data) {
    (void)widget;
    EditContext *ctx = user_data;
    const char *new_text = gtk_editable_get_text(GTK_EDITABLE(ctx->edit_entry));

    if (new_text != NULL && new_text[0] != '\0') {
        edit_todo_title(ctx->ui->list, ctx->todo_id, new_text);
    }

    ctx->ui->editing_id = 0;
    schedule_rebuild(ctx->ui);
}

static void on_delete_clicked(GtkButton *button, gpointer user_data) {
    AppUi *ui = user_data;
    int id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(button), "todo-id"));

    if (ui->editing_id == id) {
        ui->editing_id = 0;
    }

    if (remove_todo(ui->list, id) == 0) {
        schedule_rebuild(ui);
    }
}

static void on_add_clicked(GtkButton *button, gpointer user_data) {
    (void)button;
    AppUi *ui = user_data;
    const char *text = gtk_editable_get_text(GTK_EDITABLE(ui->entry));

    if (text == NULL || text[0] == '\0') {
        return;
    }

    if (add_todo(ui->list, text) == 0) {
        gtk_editable_set_text(GTK_EDITABLE(ui->entry), "");
        schedule_rebuild(ui);
    }
}

static void on_activate(GtkApplication *app, gpointer user_data) {
    AppUi *ui = user_data;

    GtkWidget *window = gtk_application_window_new(app);
    g_signal_connect(window, "destroy", G_CALLBACK(on_window_destroy), ui);
    gtk_window_set_title(GTK_WINDOW(window), "Todo Memory Lab");
    gtk_window_set_default_size(GTK_WINDOW(window), 460, 340);

    GtkWidget *root_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(root_box, 12);
    gtk_widget_set_margin_bottom(root_box, 12);
    gtk_widget_set_margin_start(root_box, 12);
    gtk_widget_set_margin_end(root_box, 12);

    GtkWidget *input_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    ui->entry = GTK_ENTRY(gtk_entry_new());
    gtk_entry_set_placeholder_text(ui->entry, "ToDoを入力...");
    gtk_widget_set_hexpand(GTK_WIDGET(ui->entry), TRUE);

    GtkWidget *add_btn = gtk_button_new_with_label("追加");
    g_signal_connect(add_btn, "clicked", G_CALLBACK(on_add_clicked), ui);
    g_signal_connect(ui->entry, "activate", G_CALLBACK(on_add_clicked), ui);

    gtk_box_append(GTK_BOX(input_box), GTK_WIDGET(ui->entry));
    gtk_box_append(GTK_BOX(input_box), add_btn);

    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroller, TRUE);

    ui->listbox = GTK_LIST_BOX(gtk_list_box_new());
    gtk_list_box_set_selection_mode(ui->listbox, GTK_SELECTION_NONE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), GTK_WIDGET(ui->listbox));

    gtk_box_append(GTK_BOX(root_box), input_box);
    gtk_box_append(GTK_BOX(root_box), scroller);
    gtk_window_set_child(GTK_WINDOW(window), root_box);

    rebuild_listbox(ui);
    gtk_window_present(GTK_WINDOW(window));
}

int main(int argc, char **argv) {
    TodoList list;
    init_list(&list);

    AppUi ui = {
        .list = &list,
        .entry = NULL,
        .listbox = NULL,
        .editing_id = 0,
        .rebuild_source_id = 0,
    };

    GtkApplication *app = gtk_application_new("com.example.TodoMemLab", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), &ui);

    int status = g_application_run(G_APPLICATION(app), argc, argv);

    g_object_unref(app);
    free_list(&list);

    return status;
}