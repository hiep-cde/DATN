package com.example.myapp.data.local.entities;

import androidx.annotation.NonNull;
import androidx.room.Entity;
import androidx.room.Index;
import androidx.room.PrimaryKey;

/**
 * Lưu lịch sử trò chuyện AI cục bộ tách biệt theo từng tài khoản (accountKey).
 */
@Entity(
        tableName = "chat_messages",
        indices = {@Index(value = {"accountKey", "timestamp"})}
)
public class ChatMessageEntity {
    @PrimaryKey(autoGenerate = true)
    public long id;

    @NonNull
    public String accountKey;

    @NonNull
    public String messageText;

    public boolean isFromUser;
    public long timestamp;

    public ChatMessageEntity(
            @NonNull String accountKey,
            @NonNull String messageText,
            boolean isFromUser,
            long timestamp) {
        this.accountKey = accountKey;
        this.messageText = messageText;
        this.isFromUser = isFromUser;
        this.timestamp = timestamp;
    }
}
