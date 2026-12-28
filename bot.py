import discord
import json
import os

# Загружаем наши правила игры
def load_permissions():
    with open('permissions.json', 'r') as f:
        return json.load(f)

config = load_permissions()
client = discord.Client(intents=discord.Intents.default())

@client.event
async def on_ready():
    print(f'П.Е.Р.С.И.К. Прайм в сети под именем {client.user}')

@client.event
async def on_message(message):
    # Игнорим самих себя
    if message.author == client.user:
        return

    user_id = str(message.author.id)

    # Проверка на вшивость (черный список)
    if user_id in config['blacklist']:
        await message.channel.send("Доступ заблокирован. Попробуй в следующей итерации вселенной.")
        return

    # Проверка прав доступа
    if user_id == config['owner_id'] or user_id in config['whitelist']:
        if message.content.startswith('!райя'):
            await message.channel.send(f"Слушаю, {message.author.name}. Система стабильна.")
            # Тут будет логика обработки команд
    else:
        await message.channel.send("У тебя нет прав для взаимодействия с фрактальной матрицей.")

# Токен подтянем из переменных окружения, мы же не хотим утечек, верно?
# client.run(os.getenv('DISCORD_TOKEN'))
