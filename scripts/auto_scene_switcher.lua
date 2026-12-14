obslua = require("obslua")

local scene_day = ""
local scene_night = ""
local time_day_hour = 9
local time_day_minute = 0
local time_night_hour = 21
local time_night_minute = 0
local last_state = nil

-- Функция для переключения на указанную сцену
function switch_to_scene(scene_name)
    local scenes = obslua.obs_frontend_get_scenes()
    if scenes ~= nil then
        for _, scene in ipairs(scenes) do
            local name = obslua.obs_source_get_name(scene)
            if name == scene_name then
                obslua.obs_frontend_set_current_scene(scene)
            end
        end
        obslua.source_list_release(scenes)
    end
end

-- Основная логика проверки времени
function check_time()
    if scene_day == "" or scene_night == "" then
        return
    end

    -- Получаем текущее время
    local current_time = os.date("*t")
    -- Переводим всё в общее количество минут от начала суток
    local current_total_minutes = current_time.hour * 60 + current_time.min

    local day_start_minutes = time_day_hour * 60 + time_day_minute
    local night_start_minutes = time_night_hour * 60 + time_night_minute

    local current_state = ""

    -- Определяем текущее состояние на основе минут
    if day_start_minutes < night_start_minutes then
        -- Стандартный график (например, с 09:30 до 21:15)
        if current_total_minutes >= day_start_minutes and current_total_minutes < night_start_minutes then
            current_state = "day"
        else
            current_state = "night"
        end
    elseif day_start_minutes > night_start_minutes then
        -- Переход через полночь (например, с 22:45 до 06:10)
        if current_total_minutes >= day_start_minutes or current_total_minutes < night_start_minutes then
            current_state = "day"
        else
            current_state = "night"
        end
    else
        -- Если пользователь задал одинаковое время до минуты
        current_state = "day"
    end

    -- Переключаем сцену только при изменении состояния
    if current_state ~= last_state then
        if current_state == "day" then
            switch_to_scene(scene_day)
        else
            switch_to_scene(scene_night)
        end
        last_state = current_state
    end
end

-- Установка значений по умолчанию для новых настроек
function script_defaults(settings)
    obslua.obs_data_set_default_int(settings, "time_day_hour", 9)
    obslua.obs_data_set_default_int(settings, "time_day_minute", 0)
    obslua.obs_data_set_default_int(settings, "time_night_hour", 21)
    obslua.obs_data_set_default_int(settings, "time_night_minute", 0)
end

-- Интерфейс настроек в OBS
function script_properties()
    local props = obslua.obs_properties_create()

    local p_day = obslua.obs_properties_add_list(props, "scene_day", "Дневная сцена:", obslua.OBS_COMBO_TYPE_LIST, obslua.OBS_COMBO_FORMAT_STRING)
    obslua.obs_properties_add_int(props, "time_day_hour", "Часы начала дня (0-23):", 0, 23, 1)
    obslua.obs_properties_add_int(props, "time_day_minute", "Минуты начала дня (0-59):", 0, 59, 1)

    local p_night = obslua.obs_properties_add_list(props, "scene_night", "Ночная сцена:", obslua.OBS_COMBO_TYPE_LIST, obslua.OBS_COMBO_FORMAT_STRING)
    obslua.obs_properties_add_int(props, "time_night_hour", "Часы начала ночи (0-23):", 0, 23, 1)
    obslua.obs_properties_add_int(props, "time_night_minute", "Минуты начала ночи (0-59):", 0, 59, 1)

    -- Заполняем выпадающие списки доступными сценами
    local scenes = obslua.obs_frontend_get_scenes()
    if scenes ~= nil then
        for _, scene in ipairs(scenes) do
            local name = obslua.obs_source_get_name(scene)
            obslua.obs_property_list_add_string(p_day, name, name)
            obslua.obs_property_list_add_string(p_night, name, name)
        end
        obslua.source_list_release(scenes)
    end

    return props
end

-- Обновление настроек пользователем
function script_update(settings)
    scene_day = obslua.obs_data_get_string(settings, "scene_day")
    scene_night = obslua.obs_data_get_string(settings, "scene_night")
    time_day_hour = obslua.obs_data_get_int(settings, "time_day_hour")
    time_day_minute = obslua.obs_data_get_int(settings, "time_day_minute")
    time_night_hour = obslua.obs_data_get_int(settings, "time_night_hour")
    time_night_minute = obslua.obs_data_get_int(settings, "time_night_minute")
    
    -- Сбрасываем статус, чтобы скрипт сразу применил нужную сцену при сохранении настроек
    last_state = nil
    check_time()
end

-- Запуск таймера при загрузке скрипта
function script_load(settings)
    -- Проверять время каждую 1000 миллисекунд (1 секунда)
    obslua.timer_add(check_time, 1000)
end

-- Остановка таймера при выгрузке скрипта
function script_unload()
    obslua.timer_remove(check_time)
end

-- Описание скрипта в окне OBS
function script_description()
    return "Автоматическое переключение сцен по заданному времени.\n\nНастройте точное время (часы и минуты) для каждой из сцен. Скрипт срабатывает при запуске программы, при смене настроек и ровно в момент наступления указанного времени."
end